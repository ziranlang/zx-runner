#ifndef ZIRAN_SHARED_IMAGE_H
#define ZIRAN_SHARED_IMAGE_H

/* Linux launchers supply a private sealed snapshot. An empty owner-only file
   indexes live snapshots with process-scoped read locks. Nothing is written
   to the index. A lock vanishes on close or process death. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int snapshot_index(void) {
  const char *root = getenv("XDG_CACHE_HOME");
  const char *suffix = "/ziran";
  if (!root || !*root) {
    root = getenv("HOME");
    suffix = "/.cache/ziran";
  }
  char path[4096];
  if (!root || *root != '/' ||
      snprintf(path, sizeof path, "%s%s", root, suffix) >= (int)sizeof path) {
    return -1;
  }
  struct stat st;
  int dir = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (dir < 0) {
    return -1;
  }
  int fd = -1;
  if (!fstat(dir, &st) && st.st_uid == geteuid() && !(st.st_mode & 077)) {
    fd = openat(dir, "image-locks",
                O_CREAT | O_RDWR | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
                    st.st_nlink != 1 || (st.st_mode & 077) || st.st_size)) {
      close(fd);
      fd = -1;
    }
  }
  close(dir);
  return fd;
}

static int sealed_snapshot(int fd, off_t length) {
  struct stat st;
  int required = F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL;
  int seals = fcntl(fd, F_GET_SEALS);
  return seals >= 0 && (seals & required) == required && !fstat(fd, &st) &&
         S_ISREG(st.st_mode) && st.st_uid == geteuid() && !st.st_nlink &&
         st.st_size == length;
}

/* The lock is only a hint. Pin the advertised object before checking its
   identity. Never open a device, FIFO or unrelated file for reading. */
static int snapshot_peer(pid_t pid, int number, int local, size_t size) {
  char path[80], name[64];
  snprintf(path, sizeof path, "/proc/%ld/fd/%d", (long)pid, number);
  int pin = open(path, O_PATH | O_CLOEXEC);
  if (pin < 0) {
    return -1;
  }
  snprintf(path, sizeof path, "/proc/self/fd/%d", pin);
  struct stat st;
  const char expected[] = "/memfd:ziran-image (deleted)";
  int candidate = -1;
  if (!fstat(pin, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
      !st.st_nlink && readlink(path, name, sizeof name) == sizeof expected - 1 &&
      !memcmp(name, expected, sizeof expected - 1)) {
    candidate = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  }
  close(pin);
  if (candidate < 0) {
    return -1;
  }
  if (sealed_snapshot(candidate, size)) {
    const void *a = mmap(NULL, size, PROT_READ, MAP_PRIVATE, local, 0);
    const void *b = mmap(NULL, size, PROT_READ, MAP_PRIVATE, candidate, 0);
    int same = a != MAP_FAILED && b != MAP_FAILED && !memcmp(a, b, size);
    if (a != MAP_FAILED) {
      munmap((void *)a, size);
    }
    if (b != MAP_FAILED) {
      munmap((void *)b, size);
    }
    if (same) {
      return candidate;
    }
  }
  close(candidate);
  return -1;
}

/* Keep a read lock for each live participant so a surviving window can
   provide the same snapshot after the first one closes. The low 16 bits
   encode its descriptor. Collisions and lost races always permit a private
   launch. The checked reader still runs on the chosen bytes. */
static int shared_image(int local, const char *path, int *index, int *held) {
  struct stat st;
  const char *enabled = getenv("ZIRAN_SHARE_IMAGE");
  size_t n = path ? strlen(path) : 0;
  if (sizeof(off_t) < 8 || n < 3 || strcmp(path + n - 3, ".zx") || !enabled ||
      strcmp(enabled, "1") || getuid() != geteuid() || stat(path, &st) ||
      !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022) ||
      st.st_size < 256 * 1024 || st.st_size > 256 * 1024 * 1024 ||
      !sealed_snapshot(local, st.st_size)) {
    return local;
  }
  int fd = snapshot_index();
  if (fd < 0) {
    return local;
  }
  uint64_t key = (uint64_t)st.st_ino ^ ((uint64_t)st.st_dev << 24) ^
                 ((uint64_t)st.st_ctim.tv_nsec << 8) ^ (uint64_t)st.st_size;
  off_t base = (off_t)((key & UINT64_C(0x3fffffffffff)) << 16);
  int keep = fcntl(local, F_DUPFD_CLOEXEC, 3);
  if (keep < 0 || keep >= 65536) {
    goto private_launch;
  }
  /* Every range ends at the same byte. The first exclusive offer therefore
     publishes a usable descriptor atomically, even with different fd numbers.
     Immediately downgrade it. A concurrent reader can use either lock type
     without waiting for the publisher to run again. */
  struct flock offer = {.l_type = F_WRLCK,
                        .l_whence = SEEK_SET,
                        .l_start = base + keep,
                        .l_len = 65536 - keep};
  if (fcntl(fd, F_SETLK, &offer)) {
    struct flock hint = {
        .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = base, .l_len = 65536};
    if (fcntl(fd, F_GETLK, &hint) ||
        (hint.l_type != F_RDLCK && hint.l_type != F_WRLCK) || hint.l_pid <= 0 ||
        hint.l_start < base + 3 || hint.l_start >= base + 65536 ||
        (hint.l_len != 1 && hint.l_len != base + 65536 - hint.l_start)) {
      goto private_launch;
    }
    int peer = snapshot_peer(hint.l_pid, (int)(hint.l_start - base), local, st.st_size);
    if (peer < 0) {
      goto private_launch;
    }
    if (dup3(peer, keep, O_CLOEXEC) < 0) {
      close(peer);
      goto private_launch;
    }
    close(local);
    local = peer;
  }
  offer.l_type = F_RDLCK;
  if (!fcntl(fd, F_SETLK, &offer)) {
    *index = fd;
    *held = keep;
    return local;
  }
private_launch:
  if (keep >= 0) {
    close(keep);
  }
  close(fd);
  return local;
}
#endif
