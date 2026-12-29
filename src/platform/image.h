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

#if defined(__linux__) && !defined(__ANDROID__) && !defined(ZX_PORTABLE)
/* A reader can retain a bounded index alongside its own verification marker.
 * The caller owns the returned bytes. Missing or damaged records return NULL. */
unsigned char *zx_digest_index(const char digest[65], size_t limit, size_t *size);
void zx_digest_record_index(const char digest[65], const unsigned char *data,
                            size_t size);
#endif

#endif
