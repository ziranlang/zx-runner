/* What a launch found out about an image, for the next launch of the same image.

   A program that lies in a build folder, or among the installed apps, has a place for
   this: one file beside it, NAME.zx.code. A new version of the image replaces what is
   there, so nothing piles up. Other programs leave nothing.

   The file names the image by its digest. Each part of it also names the program that
   wrote it, because another reader may refuse what this one took:

     image     the time stamps of the image file, which save hashing it again
     checked   the headers are valid, and which functions call builtins
     code      machine code. The runtime checks it, only as much as a launch uses. */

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

typedef struct {
  char magic[8], image[64], reserved[56];
} KeptHead;

typedef struct {
  char name[16];
  char program[64]; /* The digest of the program that wrote it, or zeros. */
  char stamp[96];   /* The identity of the file of that program. */
  char sum[64];     /* Of all this and, except for code, of the data. */
  uint64_t size;
  char reserved[8];
} KeptPart; /* The data starts and ends at a multiple of 64 bytes. */

static const char kept_magic[8] = "ZXKEPT1";

static struct {
  char path[PATH_MAX], image[65];
  const char *file;
  size_t size;
} kept;

static size_t whole(size_t size) {
  return (size + 63) & ~(size_t)63;
}

/* The folder of the installed apps, shared with their registry (see src/zx/apps.c),
   lies in the user's data folder. Other apps are beside it. */
static int data_folder(char *folder, size_t size) {
  const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
  int length = data && *data == '/'   ? snprintf(folder, size, "%s/", data)
               : home && *home == '/' ? snprintf(folder, size, "%s/.local/share/", home)
                                      : -1;
  return length > 0 && length < (int)size;
}

int zx_kept_image_place(const char *image, char *place, size_t size) {
  char *path = realpath(image, NULL), folder[PATH_MAX];
  int found = path &&
              (strstr(path, "/build/") || (data_folder(folder, sizeof folder) &&
                                           !strncmp(path, folder, strlen(folder)))) &&
              snprintf(place, size, "%s", path) < (int)size;
  free(path);
  return found;
}

void zx_kept_place(const char *place) {
  /* The code of a program that runs can lie in the old file, so it stays mapped. */
  memset(&kept, 0, sizeof kept);
  if (place && snprintf(kept.path, sizeof kept.path, "%s.code", place) >=
                   (int)sizeof kept.path) {
    kept.path[0] = 0;
  }
}

int zx_kept_has_place(void) {
  return kept.path[0] != 0;
}

void zx_kept_folder(const char *file) {
  char path[PATH_MAX];
  const char *end = strrchr(file, '/');
  if (!end || end == file || end - file >= PATH_MAX) {
    return;
  }
  memcpy(path, file, (size_t)(end - file));
  path[end - file] = 0;
  if (mkdir(path, 0777) && errno == ENOENT) {
    zx_kept_folder(path);
    mkdir(path, 0777);
  }
}

/* Names this program's file. An update changes the time of the last change even when it
   keeps the file's own date. */
static int reader_stamp(char stamp[96]) {
  struct stat status;
  memset(stamp, 0, 96);
  return !stat("/proc/self/exe", &status) &&
         snprintf(stamp, 96, "%llx %llx %llx %llx %lx",
                  (unsigned long long)status.st_dev, (unsigned long long)status.st_ino,
                  (unsigned long long)status.st_size,
                  (unsigned long long)status.st_ctim.tv_sec,
                  (unsigned long)status.st_ctim.tv_nsec) < 96;
}

static int reader_digest(char digest[65]) {
  int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return 0;
  }
  ZxSha256 hash = zx_sha256_begin();
  char block[65536];
  ssize_t n;
  while ((n = read(fd, block, sizeof block)) > 0 || (n < 0 && errno == EINTR)) {
    zx_sha256_update(&hash, block, n > 0 ? (size_t)n : 0);
  }
  close(fd);
  zx_sha256_finish(hash, digest);
  return !n;
}

static void part_sum(const char image[64], const KeptPart *part, const void *data,
                     char sum[65]) {
  ZxSha256 hash = zx_sha256_begin();
  zx_sha256_update(&hash, image, 64);
  zx_sha256_update(&hash, part, offsetof(KeptPart, sum));
  zx_sha256_update(&hash, &part->size, sizeof part->size);
  if (strcmp(part->name, "code")) {
    zx_sha256_update(&hash, data, part->size);
  }
  zx_sha256_finish(hash, sum);
}

/* The header walk spans the image and calls visit kept code in execution order.
 * On cold storage each scattered fault can wait for a separate read. Linux may
 * cap one WILLNEED request at the device's readahead window, so queue short
 * ranges. Bound speculative I/O even for images with very large resources. */
static void launch_readahead(int fd, size_t size) {
  enum { window = 128 * 1024, limit = 16 * 1024 * 1024 };

  if (size < ZX_KEPT_IMAGE) {
    return;
  }
  size_t end = size < limit ? size : limit;
  for (size_t at = 0; at < end; at += window) {
    if (posix_fadvise(fd, at, end - at < window ? end - at : window,
                      POSIX_FADV_WILLNEED)) {
      break;
    }
  }
}

/* Maps the file, unless it is mapped or somebody else can write it. */
static int kept_open(void) {
  if (kept.file || !kept.path[0]) {
    return kept.file != NULL;
  }
  int fd = open(kept.path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  struct stat st;
  if (fd < 0) {
    return 0;
  }
  void *file = MAP_FAILED;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) &&
      (st.st_uid == geteuid() || !st.st_uid) && !(st.st_mode & 022) &&
      st.st_size > (off_t)sizeof(KeptHead) && st.st_size <= INT_MAX) {
    launch_readahead(fd, (size_t)st.st_size);
    file = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  }
  close(fd);
  if (file == MAP_FAILED) {
    return 0;
  }
  if (memcmp(file, kept_magic, sizeof kept_magic)) {
    munmap(file, (size_t)st.st_size);
    return 0;
  }
  kept.file = file;
  kept.size = (size_t)st.st_size;
  return 1;
}

static const KeptPart *next_part(const KeptPart *part) {
  size_t at =
      part ? (size_t)((const char *)part - kept.file) + sizeof *part + whole(part->size)
           : sizeof(KeptHead);
  const KeptPart *next = (const KeptPart *)(const void *)(kept.file + at);
  return at + sizeof *next <= kept.size &&
                 next->size <= kept.size - at - sizeof *next &&
                 whole(next->size) <= kept.size - at - sizeof *next
             ? next
             : NULL;
}

/* The part that is whole and belongs to this image. */
static const KeptPart *find_part(const char *name) {
  const KeptPart *part = NULL;
  char sum[65];
  while (kept_open() && (part = next_part(part))) {
    if (!strncmp(part->name, name, sizeof part->name)) {
      part_sum(((const KeptHead *)(const void *)kept.file)->image, part, part + 1, sum);
      return memcmp(sum, part->sum, 64) ? NULL : part;
    }
  }
  return NULL;
}

/* The first image that is loaded after zx_kept_place is the program itself. */
static int own_image(const char digest[65]) {
  if (!kept.path[0] || strlen(digest) != 64) {
    return 0;
  }
  if (!kept.image[0]) {
    memcpy(kept.image, digest, 65);
  }
  return !strcmp(kept.image, digest);
}

static int same_image(const char digest[65]) {
  return own_image(digest) && kept_open() &&
         !memcmp(((const KeptHead *)(const void *)kept.file)->image, digest, 64);
}

static int write_all(int fd, const void *data, size_t size) {
  const char *bytes = data;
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

static int write_part(int fd, const KeptPart *part, const void *data) {
  static const char zeros[64];
  return write_all(fd, part, sizeof *part) && write_all(fd, data, part->size) &&
         write_all(fd, zeros, whole(part->size) - part->size);
}

/* Puts a part in the place of the last one of its name. Launches can have the old file
   mapped, so a new one takes its name. One launch at a time writes it. The others leave
   it at that. */
static void store_part(const char digest[65], KeptPart *part, const void *data) {
  char staged[PATH_MAX], sum[65];
  struct stat mine, there;
  if (!own_image(digest) ||
      snprintf(staged, sizeof staged, "%s.new", kept.path) >= (int)sizeof staged) {
    return;
  }
  zx_kept_folder(staged);
  int fd = open(staged, O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) {
    return;
  }
  if (flock(fd, LOCK_EX | LOCK_NB) || fstat(fd, &mine) || lstat(staged, &there) ||
      mine.st_ino != there.st_ino || mine.st_dev != there.st_dev || ftruncate(fd, 0)) {
    close(fd); /* Another launch writes, or has just finished. */
    return;
  }
  KeptHead head = {0};
  memcpy(head.magic, kept_magic, sizeof head.magic);
  memcpy(head.image, digest, sizeof head.image);
  part_sum(head.image, part, data, sum);
  memcpy(part->sum, sum, sizeof part->sum);
  int complete = write_all(fd, &head, sizeof head);
  kept.file = NULL; /* Another program can have added a part. */
  if (same_image(digest)) {
    for (const KeptPart *old = NULL; complete && (old = next_part(old));) {
      if (strncmp(old->name, part->name, sizeof old->name)) {
        complete = write_part(fd, old, old + 1);
      }
    }
  }
  complete = complete && write_part(fd, part, data);
  if (!complete || rename(staged, kept.path)) {
    unlink(staged);
  }
  close(fd);
  kept.file = NULL;
}

unsigned char *zx_kept_read(const char *name, const char digest[65], size_t limit,
                            size_t *size) {
  char stamp[96];
  const KeptPart *part = same_image(digest) ? find_part(name) : NULL;
  if (!part || part->size > limit || !reader_stamp(stamp) ||
      memcmp(part->stamp, stamp, sizeof stamp)) {
    return NULL;
  }
  unsigned char *data = malloc(part->size + 1);
  if (data) {
    memcpy(data, part + 1, part->size);
    *size = part->size;
  }
  return data;
}

void zx_kept_write(const char *name, const char digest[65], const void *data,
                   size_t size) {
  KeptPart part = {.size = size};
  snprintf(part.name, sizeof part.name, "%s", name);
  if (reader_stamp(part.stamp)) {
    store_part(digest, &part, data);
  }
}

/* The identity and the times of an image file, or 0 when they say too little. A file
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
  launch_readahead(fd, size);
  char key[65], after[65];
  /* A small image is hashed sooner than its record is read. */
  int settled = size >= ZX_KEPT_IMAGE && image_stamp(fd, size, key);
  const KeptPart *part = settled ? find_part("image") : NULL;
  if (part && part->size == 64 && !memcmp(part + 1, key, 64)) {
    memcpy(digest, ((const KeptHead *)(const void *)kept.file)->image, 64);
    digest[64] = 0;
    return;
  }
  zx_sha256_hex(bytes, size, digest);
  /* Only when the file did not change while it was read. */
  if (settled && image_stamp(fd, size, after) && !strcmp(key, after)) {
    zx_kept_write("image", digest, key, 64);
  }
}

/* Whether the image lies in the folder of this program, or below. */
static int beside_program(void) {
  char folder[PATH_MAX];
  ssize_t length = readlink("/proc/self/exe", folder, sizeof folder - 1);
  while (length > 0 && folder[length - 1] != '/') {
    length--;
  }
  return length > 0 && !strncmp(kept.path, folder, (size_t)length);
}

/* The stamp of a program is a secret of this machine, so nobody can send machine code
 * along with an image. A package does bring code, made by another copy of its runner.
 * That one holds if the image came with this runner, whose bytes it names. */
const void *zx_kept_code_open(const char digest[65], size_t *size) {
  char stamp[96], program[65];
  const KeptPart *part = same_image(digest) ? find_part("code") : NULL;
  if (!part || !reader_stamp(stamp)) {
    return NULL;
  }
  const void *code = part + 1;
  *size = part->size;
  if (memcmp(part->stamp, stamp, sizeof stamp)) {
    if (!beside_program() || !reader_digest(program) ||
        memcmp(part->program, program, 64)) {
      return NULL;
    }
    KeptPart known = *part;
    memcpy(known.stamp, stamp, sizeof stamp);
    store_part(digest, &known, code);
  }
  return code;
}

void zx_kept_code_store(const char digest[65], const void *code, size_t size) {
  KeptPart part = {.name = "code", .size = size};
  char program[65];
  if (reader_stamp(part.stamp) && reader_digest(program)) {
    memcpy(part.program, program, sizeof part.program);
    store_part(digest, &part, code);
  }
}

#endif
