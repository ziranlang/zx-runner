#ifndef ZX_RUNNER_CONSOLE_H
#define ZX_RUNNER_CONSOLE_H
#include <stddef.h>

typedef void (*ZxOutput)(void *, const char *, size_t);

enum { ZX_FAILED, ZX_FINISHED, ZX_EXPORTS, ZX_DISPLAY };
struct ZxRuntime;

/* The caller frees *json. A library without a name returns ZX_EXPORTS.
 * Supply a display slot to accept a graphical program. Keep the image alive
 * until zx_display_dispose. Otherwise borrow the image for this call. Output arrives as
 * arbitrary UTF-8 chunks. */
int zx_run_console(const unsigned char *bytes, size_t length, int list,
                   const char *name, const char *arguments, char **json, ZxOutput write,
                   void *context, struct ZxRuntime **display, char *error,
                   size_t capacity);
#endif
