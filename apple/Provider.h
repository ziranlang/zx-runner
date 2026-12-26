#ifndef ZX_APPLE_PROVIDER_H
#define ZX_APPLE_PROVIDER_H

/* MacTypes.h already declares Style. Keep the layout type private to the
 * provider's C includes, after the system frameworks have been imported. */
#define Style ZxLayoutStyle
#include "platform/gpu/controls.h"
#include "platform/gpu/renderer.h"
#include "platform/gpu/rgba.h"
#include "ui/image_draw.h"
#include "zx/ui/internal.h"
#undef Style

GpuCapture zx_apple_paint(void);
#endif
