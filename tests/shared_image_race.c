/* Linux. Run in an empty temporary directory. Start each group with no producer. */
#define _GNU_SOURCE
#include "../src/zx/shared_image.h"
#include <assert.h>
#include <sys/wait.h>

enum { SIZE = 256 * 1024, LIMIT = 10 };

static int race(int count) {
  int ready[2], start[2], results[2], finish[2];
  assert(!pipe(ready) && !pipe(start) && !pipe(results) && !pipe(finish));
  pid_t pids[LIMIT];
  for (int i = 0; i < count; i++) {
    pids[i] = fork();
    assert(pids[i] >= 0);
    if (!pids[i]) {
      alarm(10);
      close(start[1]);
      close(finish[1]);
      int fd = memfd_create("ziran-image", MFD_ALLOW_SEALING | MFD_CLOEXEC);
      assert(fd >= 3 && !ftruncate(fd, SIZE));
      assert(pwrite(fd, "z", 1, SIZE - 1) == 1);
      assert(!fcntl(fd, F_ADD_SEALS,
                    F_SEAL_SEAL | F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW));
      /* Give participants different descriptor numbers. */
      for (int j = 0; j < i; j++) {
        assert(dup(fd) >= 0);
      }
      char value;
      assert(write(ready[1], "r", 1) == 1 && read(start[0], &value, 1) == 0);
      int index = -1, keep = -1;
      int result = shared_image(fd, "app.zx", &index, &keep);
      struct stat st;
      assert(!fstat(result, &st) && sealed_snapshot(result, SIZE));
      assert(pread(result, &value, 1, SIZE - 1) == 1 && value == 'z');
      assert(write(results[1], &st.st_ino, sizeof st.st_ino) == sizeof st.st_ino);
      assert(read(finish[0], &value, 1) == 0);
      _exit(0);
    }
  }
  close(ready[1]);
  close(results[1]);
  for (int i = 0; i < count; i++) {
    char ch;
    assert(read(ready[0], &ch, 1) == 1);
  }
  close(start[1]);
  ino_t ids[LIMIT];
  int copies = 0;
  for (int i = 0; i < count; i++) {
    ino_t id;
    assert(read(results[0], &id, sizeof id) == sizeof id);
    int j = 0;
    while (j < copies && ids[j] != id) {
      j++;
    }
    if (j == copies) {
      ids[copies++] = id;
    }
  }
  close(finish[1]);
  for (int i = 0; i < count; i++) {
    int status;
    assert(waitpid(pids[i], &status, 0) == pids[i] && !status);
  }
  close(ready[0]);
  close(results[0]);
  close(start[0]);
  close(finish[0]);
  return copies;
}

int main(void) {
  char root[4096];
  assert(getcwd(root, sizeof root) && !setenv("XDG_CACHE_HOME", root, 1));
  assert(!setenv("ZIRAN_SHARE_IMAGE", "1", 1) && !mkdir("ziran", 0700));
  int source = open("app.zx", O_CREAT | O_EXCL | O_RDWR, 0600);
  assert(source >= 0 && !ftruncate(source, SIZE) && !close(source));
  int sizes[] = {2, 5, 10}, failures = 0;
  for (int i = 0; i < 3; i++) {
    int missed = 0, extra = 0;
    for (int j = 0; j < 30; j++) {
      int copies = race(sizes[i]);
      extra += copies - 1;
      missed += copies > 1;
    }
    printf("%d synchronized launches, %d/30 split groups, %d extra images\n", sizes[i],
           missed, extra);
    failures += missed;
  }
  return failures != 0;
}
