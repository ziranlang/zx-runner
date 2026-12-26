#include "display.h"
#include "zx/ui/internal.h"
#include "platform/posix/image.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef __APPLE__
#include "platform/gpu/scene.h"
extern GpuCapture zx_apple_paint(void);
#endif

static char error[1024];

static void send_event(ZxRuntime *runtime, int kind, int x, int y) {
  int delay;
  if (!zx_display_event(runtime, kind, x, y, NULL, &delay, error, sizeof error)) {
    fprintf(stderr, "%s\n", error);
    exit(1);
  }
}

static int contains(const App *scene, const char *s) {
  for (int i = 0; i < scene->ntext; i++) {
    if (strstr(scene->text[i].text, s)) {
      return 1;
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  assert(argc == 2);
  size_t size;
  void *image = zx_posix_map_file(open(argv[1], O_RDONLY), argv[1], &size);
  for (int pass = 0; pass < 2; pass++) {
    char *json;
    ZxRuntime *runtime;
    assert(zx_run_console(image, size, 0, NULL, NULL, &json, NULL, NULL, &runtime,
                          error, sizeof error) == ZX_DISPLAY);
#ifdef __APPLE__
    GpuCapture paint = zx_apple_paint();
    paint.scale = 2;
#endif
    send_event(runtime, ZX_OPEN, 320, 240);
    App *scene = &zx_ui.bundle->scene;
    assert(contains(scene, "0"));
    send_event(runtime, ZX_RESIZE, 480, 360);
    assert(scene->w == 480 && scene->h == 360);
    assert(scene->nbutton > 0);
    AppButton *button = &scene->button[0];
    int x = button->x + button->w / 2, y = button->y + button->h / 2;
    send_event(runtime, ZX_PRESS, x, y);
    send_event(runtime, ZX_TAP, x, y);
    send_event(runtime, ZX_FRAME, 0, 0);
    assert(contains(scene, "1"));
#ifdef __APPLE__
    GpuScene *frame = gpu_scene_capture(scene, &paint, error, sizeof error);
    assert(frame && gpu_scene_vertex_count(frame) > 0);
    gpu_scene_destroy(frame);
#endif
    zx_display_dispose(runtime);
  }
  munmap(image, size);
  puts("PASS native document open, resize, counter input, frame, close and reopen");
}
