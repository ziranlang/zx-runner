/* Host file loading for load.c. Memory-only ports do not include this file. */
#include "image.h"
#ifdef _WIN32
#include "windows/host.h"
#else
#include "posix/image.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <fcntl.h>
#include <sched.h>
#endif

static void release_image_file(const unsigned char *bytes, size_t size) {
#ifdef _WIN32
  (void)size;
  UnmapViewOfFile(bytes);
#else
  munmap((void *)(uintptr_t)bytes, size);
#endif
}

/* Launches a mapped image file. The launch digest store decides whether this
   image skips the header checks: a recorded digest had its headers checked
   when the image was first launched. Function bodies are checked on their
   first call in every launch, so a body the first launch never ran is still
   checked before it runs. */
static void launch_image(ZxRuntime *r, const unsigned char *bytes, size_t size,
                         const char *name, const ZxImageBindings *bindings,
                         char digest[65]) {
  (void)name;
  (void)digest;
#ifdef __GLIBC__
  /* A large program needs about as much memory again, piece by piece. Take it from the
     system in few steps, which saves thousands of page faults. Setting the first value
     stops the C library from adapting the others, so give them what it would reach. */
  if (size >= 4 * 1024 * 1024) {
    mallopt(M_TOP_PAD, 32 * 1024 * 1024);
    mallopt(M_MMAP_THRESHOLD, 32 * 1024 * 1024);
    mallopt(M_TRIM_THRESHOLD, 64 * 1024 * 1024);
  }
#endif
  /* Retain ownership even if validation throws before creating the reader. */
  r->program.mapped = bytes;
  r->program.mapped_size = size;
  r->program.release_image = release_image_file;
#if defined(__linux__) && !defined(__ANDROID__)
  if (!digest[0]) {
    zx_sha256_hex((const char *)bytes, size, digest);
  }
  if (bindings && size >= 256 * 1024) {
    /* Keep the checked header marker independent of the optional builtin
     * index. The latter covers only this reader's scan of this exact image. */
    int verified = zx_digest_verified(digest);
    if (verified) {
      zx_load_resident_trusted(r, bytes, size, NULL);
    } else {
      zx_load_resident(r, bytes, size, NULL);
    }
    ZxImageReader *reader = r->program.reader;
    char key[96], index_digest[65];
    int length = snprintf(key, sizeof key, "ziran-builtins-1:%s", digest);
    zx_sha256_hex(key, (size_t)length, index_digest);
    size_t count = r->program.function_count / 8 + 1, stored = 0;
    unsigned char *bits =
        verified ? zx_digest_index(index_digest, count, &stored) : NULL;
    if (stored != count) {
      free(bits);
      bits = NULL;
    }
    reader->binding_bits = bits ? bits : calloc(count, 1);
    visit_bindings01(r, bindings, reader->imports, reader->import_count, bits,
                     bits ? NULL : reader->binding_bits);
    if (!bits && reader->binding_bits) {
      zx_digest_record_index(index_digest, reader->binding_bits, count);
    }
    free(reader->binding_bits);
    reader->binding_bits = NULL;
    if (!verified) {
      zx_digest_record(digest);
    }
    return;
  }
  if (zx_digest_verified(digest)) {
    zx_load_resident_trusted(r, bytes, size, bindings);
    return;
  }
  zx_load_resident(r, bytes, size, bindings);
  zx_digest_record(digest);
#else
  /* No digest store on this host: every launch runs the checked decode. */
  zx_load_resident(r, bytes, size, bindings);
#endif
}

void zx_load_image_fd(ZxRuntime *r, int fd, const char *name,
                      const ZxImageBindings *bindings) {
  char digest[65] = {0};
  zx_load_image_fd_known(r, fd, name, bindings, digest);
}

void zx_load_image_fd_known(ZxRuntime *r, int fd, const char *name,
                            const ZxImageBindings *bindings, char digest[65]) {
#ifdef _WIN32
  (void)fd;
  (void)digest;
  zx_load_image_file(r, name, bindings);
#else
  size_t size = 0;
#if defined(__linux__) && !defined(__ANDROID__)
  /* Mapping closes FD. The digest also needs the file's identity and times. */
  int file = digest[0] ? -1 : fcntl(fd, F_DUPFD_CLOEXEC, 3);
#endif
  unsigned char *bytes = zx_posix_map_file(fd, name, &size);
#if defined(__linux__) && !defined(__ANDROID__)
  if (file >= 0) {
    zx_image_file_digest(file, bytes, size, digest);
    close(file);
  }
#endif
  launch_image(r, bytes, size, name, bindings, digest);
#endif
}

void zx_load_image_file(ZxRuntime *r, const char *path,
                        const ZxImageBindings *bindings) {
#ifdef _WIN32
  size_t size;
  const void *bytes = zx_windows_map_file(path, &size);
  if (!bytes) {
    zx_error("cannot open %s", path);
  }
  char digest[65] = {0};
  launch_image(r, bytes, size, path, bindings, digest);
#else
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    zx_error("cannot open %s", path);
  }
  zx_load_image_fd(r, fd, path, bindings);
#endif
}

void zx_load_file(ZxRuntime *r, const char *path) {
#ifdef _WIN32
  size_t length;
  const void *bytes = zx_windows_map_file(path, &length);
  if (!bytes) {
    zx_error("cannot open %s", path);
  }
  zx_load(r, bytes, length);
  UnmapViewOfFile(bytes);
#else
  FILE *f = fopen(path, "rb");
  if (!f) {
    zx_error("cannot open %s", path);
  }
  if (fseek(f, 0, SEEK_END) || ftell(f) < 0) {
    zx_error("cannot read %s", path);
  }
  long n = ftell(f);
  if (fseek(f, 0, SEEK_SET)) {
    zx_error("cannot read %s", path);
  }
  unsigned char *bytes = alloc((size_t)n, 1);
  if (fread(bytes, 1, (size_t)n, f) != (size_t)n || fclose(f)) {
    zx_error("cannot read %s", path);
  }
  zx_load(r, bytes, (size_t)n);
  free(bytes);
#endif
}
