#ifndef ZX_RUNNER_CONSOLE_H
#define ZX_RUNNER_CONSOLE_H
#include <stddef.h>

typedef void (*ZxOutput)(void *, const char *, size_t);
/* Borrow the image for this call. Output arrives as arbitrary UTF-8 chunks. */
int zx_run_console(const unsigned char *bytes, size_t length, ZxOutput write,
                   void *context, char *error, size_t capacity);
#endif
