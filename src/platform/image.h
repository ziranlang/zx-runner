#ifndef ZIRAN_PLATFORM_IMAGE_H
#define ZIRAN_PLATFORM_IMAGE_H

#include "../zx/image.h"

/* Host filesystem loading is excluded from the standalone runtime archive.
 * Memory-only ports use zx_load or zx_load_resident instead. */
void zx_load_file(struct ZxRuntime *, const char *path);

/* Host file API, excluded from libzx.a (ZX_PORTABLE).
 * Maps an image file and loads it resident, keeping the mapping for the
 * runtime's lifetime. A large program that has a place for what launches find out skips
 * the checked decode from its second launch on. */
void zx_load_image_file(struct ZxRuntime *, const char *path, const ZxImageBindings *);
void zx_load_image_fd(struct ZxRuntime *, int fd, const char *name,
                      const ZxImageBindings *);
/* DIGEST is the SHA-256 of a file that nobody can change any more. The caller answers
 * for both. An empty text makes the function hash the file and gives the caller the
 * digest on Linux. */
void zx_load_image_fd_known(struct ZxRuntime *, int fd, const char *name,
                            const ZxImageBindings *, char digest[65]);

#if defined(__linux__) && !defined(__ANDROID__) && !defined(ZX_PORTABLE)
/* One file holds what launches of a program find out, PLACE.code. Without a place
 * nothing stays. Smaller images than this start fast enough. */
enum { ZX_KEPT_IMAGE = 256 * 1024 };

void zx_kept_place(const char *place);
/* Whether the program has such a place. */
int zx_kept_has_place(void);
/* Makes the folder of FILE when it is missing. */
void zx_kept_folder(const char *file);
/* Gives the place for an image file. Only programs in a build folder and the user's
 * apps have one. */
int zx_kept_image_place(const char *image, char *place, size_t size);
/* A part of that file: NAME tells what it is, and DIGEST is the image. Only the same
 * program gets back what it wrote. The caller owns the bytes. NULL when they are
 * missing, damaged or longer than LIMIT. */
unsigned char *zx_kept_read(const char *name, const char digest[65], size_t limit,
                            size_t *size);
void zx_kept_write(const char *name, const char digest[65], const void *data,
                   size_t size);
/* The SHA-256 of an open image file mapped at BYTES. An unchanged file with a place is
 * hashed on its first launch only: later ones know it by its identity and times. */
void zx_image_file_digest(int fd, const void *bytes, size_t size, char digest[65]);
/* The code that zx_code_kept gave to an earlier launch of the image, or NULL. It stays
 * until the process ends. */
const void *zx_kept_code_open(const char digest[65], size_t *size);
void zx_kept_code_store(const char digest[65], const void *code, size_t size);
#endif

#endif
