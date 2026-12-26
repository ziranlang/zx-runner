#include "display.h"
#include "zx/ui/internal.h"
#include <stdio.h>
#include <stdlib.h>

static ZxRuntime *active;
static ZxRoots roots;
static ZxValue callback;
static const char *input;

static ZxValue dispatch(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t count) {
  (void)self;
  (void)count;
  int x = (int)args[1].number, y = (int)args[2].number;
  switch ((int)args[0].number) {
  case ZX_OPEN:
    zx_ui.viewport_w = x;
    zx_ui.viewport_h = y;
    zx_ui_prepare(r);
    zx_ui_timers_install(r);
    zx_start(r);
    zx_ui_open(r);
    break;
  case ZX_FRAME:
    return zx_number(zx_ui_frame_delay(zx_ui_frame(zx_frame_clock()) ? 0 : x));
  case ZX_RESIZE:
    zx_ui_resize(x, y);
    break;
  case ZX_PRESS:
    zx_ui_press_time(zx_frame_clock());
    zx_ui_pointer_down(x, y, input ? "touch" : "mouse");
    break;
  case ZX_MOVE:
    zx_ui_pointer_move(x, y);
    break;
  case ZX_RELEASE:
  case ZX_CANCEL:
    zx_ui_pointer_up(x, y, (int)args[0].number == ZX_CANCEL);
    break;
  case ZX_TAP:
    zx_ui_pointer_tap(x, y);
    break;
  case ZX_SCROLL:
    zx_ui_scroll_delta(x, y);
    break;
  case ZX_KEY:
    zx_ui_key((unsigned long)x, input ? input : "");
    break;
  default:
    zx_error("Unknown display event");
  }
  return zx_number(0);
}

int zx_display_event(ZxRuntime *r, int event, int x, int y, const char *text,
                     int *delay, char *error, size_t capacity) {
  if (!r || (event == ZX_OPEN ? active != NULL : active != r || !zx_ui.bundle)) {
    snprintf(error, capacity, "The display is unavailable");
    return 0;
  }
  if (event == ZX_OPEN) {
    active = r;
    callback = zx_native_closure(r, dispatch, NULL, 0);
    roots = (ZxRoots){r->roots, &callback, 1};
    r->roots = &roots;
  }
  input = text;
  ZxValue args[] = {zx_number(event), zx_number(x), zx_number(y)};
  ZxValue result;
  int ok = zx_protected_call(r, callback, args, 3, &result);
  input = NULL;
  if (!ok) {
    char *message = zx_to_utf8(r, zx_text(r, result));
    snprintf(error, capacity, "%s", message);
    free(message);
    return 0;
  }
  *delay = (int)result.number;
  return 1;
}

void zx_display_dispose(ZxRuntime *r) {
  if (!r) {
    return;
  }
  if (active == r) {
    if (zx_ui.bundle) {
      zx_ui_close();
    }
    zx_ui.runtime = NULL;
    zx_ui.viewport_w = zx_ui.viewport_h = 0;
    r->roots = roots.parent;
    callback = zx_void();
    active = NULL;
  }
  zx_dispose(r);
  free(r);
}
