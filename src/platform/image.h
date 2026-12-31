#ifndef ZIRAN_PLATFORM_IMAGE_H
#define ZIRAN_PLATFORM_IMAGE_H

#include "../zx/image.h"

/* Host filesystem loading is excluded from the standalone runtime archive.
 * Memory-only ports use zx_load or zx_load_resident instead. */
void zx_load_file(struct ZxRuntime *, const char *path);

/* Host file API, excluded from libzx.a (ZX_PORTABLE).
 * Maps an image file and loads it resident, keeping the mapping for the
 * runtime's lifetime. When the platform keeps a digest store, a launch whose
 * sha256 is recorded there skips the checked decode and the first checked
 * launch records the digest. */
void zx_load_image_file(struct ZxRuntime *, const char *path, const ZxImageBindings *);
void zx_load_image_fd(struct ZxRuntime *, int fd, const char *name,
                      const ZxImageBindings *);
/* DIGEST is the SHA-256 of a file that nobody can change any more. The caller answers
 * for both. An empty text makes the function hash the file and gives the caller the
 * digest, if this host keeps digests. */
void zx_load_image_fd_known(struct ZxRuntime *, int fd, const char *name,
                            const ZxImageBindings *, char digest[65]);

#if defined(__linux__) && !defined(__ANDROID__) && !defined(ZX_PORTABLE)
/* A reader can retain a bounded index alongside its own verification marker.
 * The caller owns the returned bytes. Missing or damaged records return NULL. */
unsigned char *zx_digest_index(const char digest[65], size_t limit, size_t *size);
void zx_digest_record_index(const char digest[65], const unsigned char *data,
                            size_t size);
/* The SHA-256 of an open image file mapped at BYTES. An unchanged file is hashed on its
 * first launch only: later ones find the digest by the file's identity and times. */
void zx_image_file_digest(int fd, const void *bytes, size_t size, char digest[65]);
/* The code that zx_code_kept gave to an earlier launch of the image, or NULL. It stays
 * until the process ends. */
const void *zx_kept_code_open(const char digest[65], size_t *size);
void zx_kept_code_store(const char digest[65], const void *code, size_t size);
#endif

#endif
