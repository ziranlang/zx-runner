/* The launch digest store for resident image launches: `<apps root>/verified/`
   holds one marker file per verified digest. A digest enters the store when a
   launch fully checks its image; later launches of the same image skip the
   checked decode, as long as the same program reads it. The store lives under the
   application root, the same trust domain as the installed-app registry, so marker
   presence means the runtime itself completed a checked launch of exactly those bytes.
 */

#include "runtime.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include "../platform/image.h"
#include "sha256.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* The application root, shared with the installed-app registry (see
   src/zx/apps.c): an explicit ZIRAN_APPS_ROOT, or the XDG data home. */
static const char *verified_root(void) {
  static char root[4096];
  const char *override_root = getenv("ZIRAN_APPS_ROOT");
  if (override_root && *override_root) {
    return override_root;
  }
  const char *xdg = getenv("XDG_DATA_HOME");
  if (xdg && *xdg) {
    if (snprintf(root, sizeof root, "%s/ziran/apps", xdg) < (int)sizeof root) {
      return root;
    }
  }
  const char *home = getenv("HOME");
  if (!home || !*home) {
    return NULL;
  }
  if (snprintf(root, sizeof root, "%s/.local/share/ziran/apps", home) >=
      (int)sizeof root) {
    return NULL;
  }
  return root;
}

static int marker_path(const char digest[65], char *path, size_t size) {
  const char *root = verified_root();
  return root && snprintf(path, size, "%s/verified/%s", root, digest) < (int)size;
}

/* Names this program's file. Another reader may refuse what this one took, so a
   marker holds only for the file that wrote it. An update changes the time of the
   last change even when it keeps the file's own date. */
static int reader_identity(char *text, size_t size) {
  struct stat status;
  if (stat("/proc/self/exe", &status)) {
    return 0;
  }
  int length = snprintf(
      text, size, "%llx %llx %llx %llx %lx\n", (unsigned long long)status.st_dev,
      (unsigned long long)status.st_ino, (unsigned long long)status.st_size,
      (unsigned long long)status.st_ctim.tv_sec, (unsigned long)status.st_ctim.tv_nsec);
  return length > 0 && length < (int)size ? length : 0;
}

int zx_digest_verified(const char digest[65]) {
  char path[4200], reader[128], marker[128];
  int length = reader_identity(reader, sizeof reader);
  if (!length || !marker_path(digest, path, sizeof path)) {
    return 0;
  }
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    return 0;
  }
  ssize_t count = read(fd, marker, sizeof marker);
  close(fd);
  return count == length && !memcmp(marker, reader, (size_t)length);
}

static void store_marker(const char digest[65], const void *record, size_t size) {
  char path[4200];
  const char *root = verified_root();
  if (!marker_path(digest, path, sizeof path)) {
    return;
  }
  char store[4096];
  if (snprintf(store, sizeof store, "%s/verified", root) >= (int)sizeof store) {
    return;
  }
  if (mkdir(root, 0700) && errno == ENOENT) {
    /* Nothing of ours is in the data folder yet. */
    char parent[4096];
    char *end = memcpy(parent, root, strlen(root) + 1);
    end = strrchr(end, '/');
    if (!end || end == parent) {
      return;
    }
    *end = 0;
    if (mkdir(parent, 0700) && errno != EEXIST) {
      return;
    }
    if (mkdir(root, 0700) && errno != EEXIST) {
      return;
    }
  }
  if (mkdir(store, 0700) && errno != EEXIST) {
    return;
  }
  /* A marker that is cut short, or mixed from two programs, vouches for nothing. */
  int fd = open(
      path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
  if (fd >= 0) {
    ssize_t written = write(fd, record, size);
    (void)written;
    close(fd);
  }
}

void zx_digest_record(const char digest[65]) {
  char reader[128];
  int length = reader_identity(reader, sizeof reader);
  if (length) {
    store_marker(digest, reader, (size_t)length);
  }
}

/* Bind the index to both the image key and the reader. A partial write,
 * a swapped file or a changed executable requires another checked load. */
static void index_digest(const char digest[65], const void *record, size_t length,
                         char sum[65]) {
  ZxSha256 hash = zx_sha256_begin();
  zx_sha256_update(&hash, digest, 64);
  zx_sha256_update(&hash, record, length);
  zx_sha256_finish(hash, sum);
}

void zx_digest_record_index(const char digest[65], const unsigned char *data,
                            size_t size) {
  char reader[128];
  int length = reader_identity(reader, sizeof reader);
  if (!length || !size || size > SIZE_MAX - sizeof reader - 65) {
    return;
  }
  size_t end = length + size;
  char *record = malloc(end + 65);
  if (record) {
    memcpy(record, reader, length);
    memcpy(record + length, data, size);
    index_digest(digest, record, end, record + end);
    store_marker(digest, record, end + 65);
    free(record);
  }
}

unsigned char *zx_digest_index(const char digest[65], size_t limit, size_t *size) {
  char path[4200], reader[128], sum[65];
  int length = reader_identity(reader, sizeof reader);
  if (!length || !marker_path(digest, path, sizeof path)) {
    return NULL;
  }
  int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    return NULL;
  }
  struct stat st;
  unsigned char *record = NULL;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > length + 65 &&
      (uint64_t)st.st_size - length - 65 <= limit) {
    size_t end = (size_t)st.st_size - 65;
    record = malloc(end + 65);
    if (record) {
      if (read(fd, record, end + 65) == st.st_size && !memcmp(record, reader, length)) {
        index_digest(digest, record, end, sum);
        if (!memcmp(record + end, sum, 65)) {
          close(fd);
          *size = end - length;
          return memmove(record, record + length, *size);
        }
      }
      free(record);
    }
  }
  close(fd);
  return NULL;
}

/* The key under which an image file's digest is kept, or 0 when it cannot be. A file
 * from the last seconds can change again without another time, so it is hashed each
 * time. A file without a name never comes back. */
static int image_stamp(int fd, size_t size, char key[65]) {
  static const char domain[] = "ziran-image-file-1";
  struct stat st;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) || !st.st_nlink ||
      (uint64_t)st.st_size != size || st.st_ctim.tv_sec + 2 >= time(NULL)) {
    return 0;
  }
  int64_t stamp[] = {(int64_t)st.st_dev,          (int64_t)st.st_ino,
                     (int64_t)st.st_size,         (int64_t)st.st_mtim.tv_sec,
                     (int64_t)st.st_mtim.tv_nsec, (int64_t)st.st_ctim.tv_sec,
                     (int64_t)st.st_ctim.tv_nsec};
  ZxSha256 hash = zx_sha256_begin();
  zx_sha256_update(&hash, domain, sizeof domain);
  zx_sha256_update(&hash, stamp, sizeof stamp);
  zx_sha256_finish(hash, key);
  return 1;
}

void zx_image_file_digest(int fd, const void *bytes, size_t size, char digest[65]) {
  char key[65], after[65];
  /* A small image is hashed sooner than its record is read. */
  int kept = size >= 256 * 1024 && image_stamp(fd, size, key);
  if (kept) {
    size_t length = 0;
    unsigned char *known = zx_digest_index(key, 64, &length);
    if (known && length == 64) {
      memcpy(digest, known, 64);
      digest[64] = 0;
      free(known);
      return;
    }
    free(known);
  }
  zx_sha256_hex(bytes, size, digest);
  /* Only when the file did not change while it was read. */
  if (kept && image_stamp(fd, size, after) && !strcmp(key, after)) {
    zx_digest_record_index(key, (const unsigned char *)digest, 64);
  }
}

/* Machine code that this file wrote for an image, one file for each image in the
 * compiler cache, which trims it. The reader's identity and the image's digest come
 * before the code. The runtime checks the code itself, only as much as a launch uses.
 */
enum { CODE_IDENTITY = 128, CODE_HEAD = 192 };

/* Cache the executable digest under its local file identity. A replacement
 * gets another index, but identical runner bytes use the same code on every
 * installation. Verification markers themselves stay local to one reader. */
static int code_reader(char reader[CODE_IDENTITY]) {
  char stamp[128], key[65];
  int length = reader_identity(stamp, sizeof stamp);
  if (!length) {
    return 0;
  }
  ZxSha256 hash = zx_sha256_begin();
  static const char domain[] = "ziran-code-reader-1";
  zx_sha256_update(&hash, domain, sizeof domain);
  zx_sha256_update(&hash, stamp, (size_t)length);
  zx_sha256_finish(hash, key);
  size_t size;
  unsigned char *known = zx_digest_index(key, 64, &size);
  if (known && size == 64) {
    memcpy(reader, known, 64);
    free(known);
    return 1;
  }
  free(known);
  int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return 0;
  }
  hash = zx_sha256_begin();
  char block[16384];
  for (;;) {
    ssize_t n = read(fd, block, sizeof block);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      close(fd);
      if (n < 0) {
        return 0;
      }
      break;
    }
    zx_sha256_update(&hash, block, (size_t)n);
  }
  zx_sha256_finish(hash, reader);
  zx_digest_record_index(key, (const unsigned char *)reader, 64);
  return 1;
}

/* Opens the folder and names the file. */
static int code_file(const char digest[65], char reader[CODE_HEAD], char name[80],
                     int create) {
  static const char key[] = "ziran-kept-code-1";
  const char *root = getenv("XDG_CACHE_HOME"), *suffix = "";
  if (!root || *root != '/') {
    root = getenv("HOME");
    suffix = "/.cache";
  }
  char path[4096], sum[65];
  memset(reader, 0, CODE_HEAD);
  if (strlen(digest) != 64 || !root || *root != '/' || !code_reader(reader) ||
      snprintf(path, sizeof path, "%s%s/ziran/native", root, suffix) >=
          (int)sizeof path) {
    return -1;
  }
  ZxSha256 hash = zx_sha256_begin();
  zx_sha256_update(&hash, key, sizeof key);
  zx_sha256_update(&hash, digest, 64);
  zx_sha256_update(&hash, reader, CODE_IDENTITY);
  zx_sha256_finish(hash, sum);
  memcpy(reader + CODE_IDENTITY, digest, 64);
  snprintf(name, 80, "%s.code", sum);
  if (create) {
    /* The user's cache folder, ours in it and the one for native code. */
    char *native = strrchr(path, '/'), *ours = native - strlen("/ziran");
    for (char *end = ours; end; end = end == ours ? native : NULL) {
      *end = 0;
      mkdir(path, 0700);
      *end = '/';
    }
    mkdir(path, 0700);
  }
  int folder = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  struct stat st;
  if (folder >= 0 &&
      (fstat(folder, &st) || st.st_uid != geteuid() || (st.st_mode & 022))) {
    close(folder);
    return -1;
  }
  return folder;
}

const void *zx_kept_code_open(const char digest[65], size_t *size) {
  char reader[CODE_HEAD], name[80];
  int folder = code_file(digest, reader, name, 0);
  if (folder < 0) {
    return NULL;
  }
  int fd = openat(folder, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  close(folder);
  struct stat st;
  if (fd < 0) {
    return NULL;
  }
  char *file = MAP_FAILED;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
      !(st.st_mode & 022) && st.st_size > CODE_HEAD && st.st_size <= INT_MAX) {
    file = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  }
  close(fd);
  if (file == MAP_FAILED) {
    return NULL;
  }
  if (memcmp(file, reader, CODE_HEAD)) {
    munmap(file, (size_t)st.st_size);
    return NULL;
  }
  *size = (size_t)st.st_size - CODE_HEAD;
  return file + CODE_HEAD;
}

static int write_all(int fd, const char *bytes, size_t size) {
  while (size) {
    ssize_t n = write(fd, bytes, size);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      return 0;
    }
    bytes += n;
    size -= (size_t)n;
  }
  return 1;
}

void zx_kept_code_store(const char digest[65], const void *code, size_t size) {
  char reader[CODE_HEAD], name[80], stage[96];
  int folder = code_file(digest, reader, name, 1);
  if (folder < 0) {
    return;
  }
  /* Another launch may have the old file mapped, so a new one takes its name. */
  snprintf(stage, sizeof stage, ".%s.%ld", name, (long)getpid());
  /* Writers can overlap. Retention takes the exclusive lock before removing
     abandoned stages, including when the cache spans PID namespaces. */
  if (flock(folder, LOCK_SH)) {
    close(folder);
    return;
  }
  int flags = O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC;
  int fd = openat(folder, stage, flags, 0600);
  if (fd < 0 && errno == EEXIST && !flock(folder, LOCK_EX | LOCK_NB)) {
    /* The kernel may have reassigned an interrupted writer's PID to us. */
    struct stat st;
    if (!fstatat(folder, stage, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode) &&
        st.st_uid == geteuid() && !(st.st_mode & 022) && st.st_nlink == 1 &&
        !unlinkat(folder, stage, 0)) {
      fd = openat(folder, stage, flags, 0600);
    }
  }
  if (fd >= 0) {
    int whole = write_all(fd, reader, CODE_HEAD) && write_all(fd, code, size);
    if (close(fd) || !whole || renameat(folder, stage, folder, name)) {
      unlinkat(folder, stage, 0);
    }
  }
  close(folder);
}

#else

/* No digest store on this host: every launch runs the checked decode. */
int zx_digest_verified(const char digest[65]) {
  (void)digest;
  return 0;
}

void zx_digest_record(const char digest[65]) {
  (void)digest;
}

#endif
