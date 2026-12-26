#include "console.h"
#include "zx/image.h"
#include "platform/launch_json.h"
#include <stdlib.h>
#include <time.h>

static void wait_us(unsigned delay) {
  nanosleep(&(struct timespec){0, (long)delay * 1000}, NULL);
}

static ZxValue execute(ZxRuntime *runtime, ZxValue self, const ZxValue *args,
                       size_t count) {
  (void)self;
  if (count == 2) {
    zx_launch_call_json(runtime, args[0], args[1]);
  } else if (count == 1 || zx_image_is_library(runtime)) {
    return zx_launch_json(runtime, zx_launch_exports(runtime));
  } else if (runtime->program.view >= 0) {
    zx_error("This program requires a display provider. Open it in the graphical ZX "
             "Runner.");
  } else {
    zx_start(runtime);
  }
  zx_launch_drain(runtime, wait_us, NULL, NULL);
  ZxValue result = zx_launch_result(runtime);
  return count ? zx_launch_json(runtime, result) : zx_void();
}

int zx_run_console(const unsigned char *bytes, size_t length, int list,
                   const char *name, const char *arguments, char **json, ZxOutput write,
                   void *context, ZxRuntime **display, char *error, size_t capacity) {
  *json = NULL;
  if (display) {
    *display = NULL;
  }
  ZxRuntime *runtime = calloc(1, sizeof *runtime);
  if (!runtime) {
    snprintf(error, capacity, "Cannot allocate the ZX runtime");
    return 0;
  }
  int ok = zx_protected_load(runtime, bytes, length, error, capacity);
  if (ok) {
    if (display && !list && !name && runtime->program.view >= 0) {
      *display = runtime;
      return ZX_DISPLAY;
    }
    runtime->write = write;
    runtime->host = context;
    ZxValue result;
    ZxValue start = zx_native_closure(runtime, execute, NULL, 0);
    ZxValue inputs[2] = {zx_void(), zx_void()};
    if (name) {
      inputs[0] = zx_utf8(runtime, name);
      inputs[1] = zx_utf8(runtime, arguments ? arguments : "[]");
    }
    ok = zx_protected_call(runtime, start, inputs, name ? 2 : list ? 1 : 0, &result);
    if (ok && result.type != ZX_VOID) {
      *json = zx_to_utf8(runtime, result);
      ok = name ? ZX_FINISHED : ZX_EXPORTS;
    }
    if (!ok) {
      char *message = zx_to_utf8(runtime, zx_text(runtime, result));
      snprintf(error, capacity, "%s", message);
      free(message);
    }
  }
  zx_dispose(runtime);
  free(runtime);
  return ok;
}
