#ifndef ZX_RUNNER_DISPLAY_H
#define ZX_RUNNER_DISPLAY_H
#include "console.h"

enum {
  ZX_OPEN,
  ZX_FRAME,
  ZX_RESIZE,
  ZX_PRESS,
  ZX_MOVE,
  ZX_RELEASE,
  ZX_CANCEL,
  ZX_SCROLL,
  ZX_KEY,
  ZX_TAP
};

/* The shared UI adapter has one active surface per process. Events are serialized
 * on the window thread. Negative frame delays suspend drawing until new input. */
int zx_display_event(struct ZxRuntime *, int event, int x, int y, const char *text,
                     int *delay, char *error, size_t capacity);
void zx_display_dispose(struct ZxRuntime *);
#endif
