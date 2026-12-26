#include "console.h"
#include "zx/image.h"
#include "zx/launch.h"
#include <stdlib.h>
#include <time.h>

static ZxValue execute(ZxRuntime *runtime, ZxValue self, const ZxValue *args,
                       size_t count) {
  (void)self;
  (void)args;
  (void)count;
  if (runtime->program.view >= 0) {
    zx_error("This program requires a display provider. Open it in the graphical ZX "
             "Runner.");
  }
  if (zx_image_is_library(runtime)) {
    zx_error("This file is a library. Open it in ZX Runner with export support.");
  }
  zx_start(runtime);
  while (zx_async_pending(runtime)) {
    if (!zx_async_pump(runtime)) {
      if (zx_async_stuck(runtime)) {
        break;
      }
      unsigned delay = zx_async_wait_us(runtime);
      nanosleep(&(struct timespec){0, (long)delay * 1000}, NULL);
    }
  }
  zx_async_check_root(runtime);
  return zx_launch_result(runtime);
}

int zx_run_console(const unsigned char *bytes, size_t length, ZxOutput write,
                   void *context, char *error, size_t capacity) {
  ZxRuntime *runtime = calloc(1, sizeof *runtime);
  if (!runtime) {
    snprintf(error, capacity, "Cannot allocate the ZX runtime");
    return 0;
  }
  int ok = zx_protected_load(runtime, bytes, length, error, capacity);
  if (ok) {
    runtime->write = write;
    runtime->host = context;
    ZxValue result;
    ZxValue start = zx_native_closure(runtime, execute, NULL, 0);
    ok = zx_protected_call(runtime, start, NULL, 0, &result);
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
