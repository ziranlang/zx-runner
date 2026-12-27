/* Compile on Linux and run in an empty private temporary directory. */
#define _GNU_SOURCE
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <sys/mman.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>

/* Fail one of the two comparison mappings, without starving the test process
   or changing the limits of other launches. All other mappings are real. */
static int fail_mapping, mapping_calls;

static void *test_mapping(void *address, size_t length, int protection, int flags,
                          int fd, off_t offset) {
  if (fail_mapping && ++mapping_calls == fail_mapping) {
    errno = ENOMEM;
    return MAP_FAILED;
  }
  return mmap(address, length, protection, flags, fd, offset);
}

#define mmap test_mapping
#include "../src/zx/shared_image.h"
#undef mmap

enum { SIZE = 512 * 1024 };

static int snapshot(char value, int seal) {
  int fd = memfd_create("ziran-image", MFD_ALLOW_SEALING);
  assert(fd > 2 && !ftruncate(fd, SIZE));
  assert(pwrite(fd, &value, 1, SIZE - 1) == 1);
  if (seal) {
    assert(!fcntl(fd, F_ADD_SEALS,
                  F_SEAL_SEAL | F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW));
    assert(pwrite(fd, "!", 1, 0) < 0 && ftruncate(fd, SIZE + 1) < 0);
  }
  return fd;
}

static ino_t identity(int fd) {
  struct stat st;
  assert(!fstat(fd, &st));
  return st.st_ino;
}

static void consumer(ino_t expected, char value, int seal, int reuse) {
  int index = -1, held = -1;
  int local = snapshot(value, seal);
  ino_t original = identity(local);
  int result = shared_image(local, "app.zx", &index, &held);
  assert(identity(result) == (reuse ? expected : original));
  if (reuse) {
    assert(held >= 3 && (fcntl(result, F_GETFL) & O_ACCMODE) == O_RDONLY);
    assert(fcntl(result, F_GETFD) & FD_CLOEXEC);
  }
  if (fail_mapping) {
    assert(index == -1 && held == -1 && result == local);
    char byte;
    assert(pread(result, &byte, 1, SIZE - 1) == 1 && byte == value);
    assert(sealed_snapshot(result, SIZE));
  }
  if (held >= 0) {
    assert((fcntl(index, F_GETFD) & FD_CLOEXEC) && (fcntl(held, F_GETFD) & FD_CLOEXEC));
    close(index);
    close(held);
  }
  close(result);
}

static int entries(const char *path) {
  DIR *dir = opendir(path);
  assert(dir);
  int count = 0;
  while (readdir(dir)) {
    count++;
  }
  assert(!closedir(dir));
  return count;
}

static void no_comparison_maps(void) {
  FILE *maps = fopen("/proc/self/maps", "r");
  assert(maps);
  char line[4096];
  while (fgets(line, sizeof line, maps)) {
    assert(!strstr(line, "memfd:ziran-image"));
  }
  assert(feof(maps) && !fclose(maps));
}

static void mapping_pressure(ino_t first) {
  int fds = entries("/proc/self/fd");
  for (int at = 1; at <= 2; at++) {
    mapping_calls = 0;
    fail_mapping = at;
    consumer(first, 'a', 1, 0);
    fail_mapping = 0;
    assert(mapping_calls >= at && entries("/proc/self/fd") == fds);
    no_comparison_maps();
    consumer(first, 'a', 1, 1);
  }
}

static void check_cycles(ino_t first) {
  int fds = entries("/proc/self/fd"), tasks = entries("/proc/self/task");
  for (int i = 0; i < 100; i++) {
    consumer(first, 'a', 1, 1);
    consumer(first, 'b', 1, 0);
    assert(entries("/proc/self/fd") == fds && entries("/proc/self/task") == tasks);
    no_comparison_maps();
  }
}

/* Exhaust each descriptor acquisition in turn while an eligible peer is live.
   The two directory/index opens overlap. After the directory closes its slot
   can be reused by the local duplicate, then the peer pin and read handle. */
static void descriptor_pressure(ino_t first) {
  struct rlimit limit;
  assert(!getrlimit(RLIMIT_NOFILE, &limit));
  int fds = entries("/proc/self/fd");
  for (int available = 0; available <= 4; available++) {
    int local = snapshot('a', 1), index = -1, held = -1;
    ino_t original = identity(local);
    int slots[5];
    for (int i = 0; i <= available; i++) {
      slots[i] = dup(local);
      assert(slots[i] >= 3);
    }
    struct rlimit low = {(rlim_t)slots[available], limit.rlim_max};
    for (int i = 0; i <= available; i++) {
      assert(!close(slots[i]));
    }
    assert(!setrlimit(RLIMIT_NOFILE, &low));
    int result = shared_image(local, "app.zx", &index, &held);
    assert(!setrlimit(RLIMIT_NOFILE, &limit));
    if (available < 4) {
      assert(result == local && identity(result) == original);
      assert(index == -1 && held == -1);
    } else {
      assert(identity(result) == first && index >= 3 && held >= 3);
      assert(!close(index) && !close(held));
    }
    char last;
    assert(pread(result, &last, 1, SIZE - 1) == 1 && last == 'a');
    assert(!close(result) && entries("/proc/self/fd") == fds);
  }
}

static void private_index(ino_t first) {
  const char *index = "ziran/image-locks", *other = "ziran/other";
  struct stat st;
  assert(!stat(index, &st) && S_ISREG(st.st_mode) && !st.st_size &&
         !(st.st_mode & 077));
  assert(!chmod(index, 0644));
  consumer(first, 'a', 1, 0);
  assert(!chmod(index, 0600) && !link(index, other));
  consumer(first, 'a', 1, 0);
  assert(!unlink(other) && !rename(index, other) && !symlink("other", index));
  consumer(first, 'a', 1, 0);
  assert(!unlink(index) && !rename(other, index));
  assert(!stat(index, &st) && !st.st_size && st.st_nlink == 1);
  consumer(first, 'a', 1, 1);
}

static void peers(ino_t expected, int count) {
  int start[2];
  assert(!pipe(start));
  pid_t children[10];
  for (int i = 0; i < count; i++) {
    children[i] = fork();
    assert(children[i] >= 0);
    if (!children[i]) {
      close(start[1]);
      char ch;
      assert(!read(start[0], &ch, 1));
      consumer(expected, 'a', 1, 1);
      _exit(0);
    }
  }
  close(start[0]);
  close(start[1]);
  for (int i = 0; i < count; i++) {
    int status;
    assert(waitpid(children[i], &status, 0) == children[i] && !status);
  }
}

int main(void) {
  char root[4096];
  assert(getcwd(root, sizeof root) && !setenv("XDG_CACHE_HOME", root, 1));
  assert(!setenv("ZIRAN_SHARE_IMAGE", "1", 1) && !mkdir("ziran", 0700));
  int source = open("app.zx", O_CREAT | O_EXCL | O_RDWR, 0600);
  assert(source >= 0 && !ftruncate(source, SIZE) && !close(source));
  int ready[2];
  assert(!pipe(ready));
  pid_t child = fork();
  assert(child >= 0);
  if (!child) {
    close(ready[0]);
    int index = -1, held = -1;
    int file = shared_image(snapshot('a', 1), "app.zx", &index, &held);
    ino_t id = identity(file);
    assert(held >= 3 && write(ready[1], &id, sizeof id) == sizeof id);
    close(file);
    alarm(10);
    pause();
    _exit(2);
  }
  close(ready[1]);
  ino_t first;
  assert(read(ready[0], &first, sizeof first) == sizeof first);
  close(ready[0]);
  consumer(first, 'a', 1, 1);
  assert(!kill(child, SIGSTOP));
  int stopped;
  assert(waitpid(child, &stopped, WUNTRACED) == child && WIFSTOPPED(stopped));
  check_cycles(first);
  peers(first, 2);
  peers(first, 5);
  peers(first, 10);
  assert(!kill(child, SIGCONT));
  assert(!chmod("ziran", 0755));
  consumer(first, 'a', 1, 0);
  assert(!chmod("ziran", 0700));
  private_index(first);
  descriptor_pressure(first);
  mapping_pressure(first);
  consumer(first, 'b', 1, 0);
  consumer(first, 'a', 0, 0);
  assert(!unsetenv("ZIRAN_SHARE_IMAGE"));
  consumer(first, 'a', 1, 0);
  assert(!setenv("ZIRAN_SHARE_IMAGE", "1", 1));
  int index = -1, held = -1;
  int survivor = shared_image(snapshot('a', 1), "app.zx", &index, &held);
  assert(identity(survivor) == first);
  assert(!kill(child, SIGKILL) && waitpid(child, NULL, 0) == child);
  char last;
  assert(pread(survivor, &last, 1, SIZE - 1) == 1 && last == 'a');
  pid_t next = fork();
  assert(next >= 0);
  if (!next) {
    close(survivor);
    close(held);
    close(index);
    consumer(first, 'a', 1, 1);
    _exit(0);
  }
  int status;
  assert(waitpid(next, &status, 0) == next && !status);
  source = open("updated.zx", O_CREAT | O_EXCL | O_RDWR, 0600);
  assert(source >= 0 && !ftruncate(source, SIZE) && !close(source));
  assert(!rename("updated.zx", "app.zx"));
  next = fork();
  assert(next >= 0);
  if (!next) {
    consumer(first, 'a', 1, 0);
    _exit(0);
  }
  assert(waitpid(next, &status, 0) == next && !status);
  assert(pread(survivor, &last, 1, SIZE - 1) == 1 && last == 'a');
  close(survivor);
  close(held);
  close(index);
  consumer(first, 'a', 1, 0);
  puts("PASS 100 reuse/mismatch cycles, mapping failures, stalled peers, rollback, "
       "death and replacement");
}
