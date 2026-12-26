#import "Surface.h"
#if TARGET_OS_OSX
#import <OpenGL/gl3.h>
#else
#import <OpenGLES/ES3/gl.h>
#endif
#include "platform/gpu/renderer.h"
#include "zx/ui/internal.h"

extern GpuCapture zx_apple_paint(void);

@implementation ZXDocument {
@public
  struct ZxRuntime *runtime;
@private
  id image;
}

- (instancetype)initWithRuntime:(struct ZxRuntime *)value image:(id)owner {
  if ((self = [super init])) {
    runtime = value;
    image = owner;
  }
  return self;
}

- (void)close {
  zx_display_dispose(runtime);
  runtime = NULL;
  image = nil;
}

- (void)dealloc {
  [self close];
}

@end

// The shared native UI owns one active document. SwiftUI owns the window bounds.
static const App *page;
static double density = 1;
static BOOL dirty;
static GpuHold hold;
static unsigned modifiers;

void platform_window_options(const PlatformWindowOptions *options) {
}

int platform_monitor_bounds(int *x, int *y, int *w, int *h) {
  return 0;
}

int platform_window_bounds(int x, int y, int w, int h) {
  return 0;
}

double platform_display_scale(void) {
  return density;
}

void platform_redraw(const App *app) {
  page = app;
  dirty = YES;
}

int platform_apply(const App *app) {
  platform_redraw(app);
  return 0;
}

int platform_open(const App *app) {
  return platform_apply(app) >= 0;
}

void platform_close(void) {
  page = NULL;
  hold = (GpuHold){0};
  dirty = NO;
}

double platform_hold(int owner) {
  double now = zx_frame_clock();
  gpu_hold_add(&hold, owner, now);
  return now;
}

int platform_wake(int descriptor, int on) {
  return -1;
}

unsigned platform_modifiers(void) {
  return modifiers;
}

int platform_dropped(const char *out[], int max) {
  return 0;
}

const char *platform_composition_text(void) {
  return "";
}

int platform_composition_caret(int *caret, int *start, int *end) {
  if (caret) {
    *caret = -1;
  }
  if (start) {
    *start = -1;
  }
  if (end) {
    *end = -1;
  }
  return 0;
}

void platform_open_url(const char *url) {
  if (!url) {
    return;
  }
  NSURL *target = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
  if (!target.host.length ||
      ![@[ @"http", @"https" ] containsObject:target.scheme.lowercaseString]) {
    return;
  }
#if TARGET_OS_OSX
  [NSWorkspace.sharedWorkspace openURL:target];
#else
  [UIApplication.sharedApplication openURL:target options:@{} completionHandler:nil];
#endif
}

void platform_clipboard_write(const char *text) {
  NSString *s = [NSString stringWithUTF8String:text];
  if (!s) {
    return;
  }
#if TARGET_OS_OSX
  [NSPasteboard.generalPasteboard clearContents];
  [NSPasteboard.generalPasteboard setString:s forType:NSPasteboardTypeString];
#else
  UIPasteboard.generalPasteboard.string = s;
#endif
}

void platform_clipboard_read(void) {
#if TARGET_OS_OSX
  NSString *s = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
#else
  NSString *s = UIPasteboard.generalPasteboard.string;
#endif
  free(zx_ui.paste_target);
  zx_ui.paste_target = NULL;
  if (s.length) {
    zx_ui_input_insert(s.UTF8String);
  }
}

ZXSurface *ZXMakeSurface(void) {
#if TARGET_OS_OSX
  NSOpenGLPixelFormatAttribute attrs[] = {NSOpenGLPFAOpenGLProfile,
                                          NSOpenGLProfileVersion4_1Core,
                                          NSOpenGLPFADoubleBuffer,
                                          NSOpenGLPFAColorSize,
                                          24,
                                          0};
  NSOpenGLPixelFormat *format = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs];
  ZXSurface *view = [[ZXSurface alloc] initWithFrame:NSZeroRect pixelFormat:format];
  view.wantsBestResolutionOpenGLSurface = YES;
#else
  EAGLContext *gl = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
  ZXSurface *view = [[ZXSurface alloc] initWithFrame:CGRectZero context:gl];
  view.enableSetNeedsDisplay = YES;
#endif
  return view;
}

@implementation ZXSurface {
  GpuRenderer *renderer;
  GpuScene *scene;
  GpuCapture paint;
  NSTimer *timer;
  CGPoint start;
  BOOL dragged, failed;
  int width, height, quiet, delay;
}

- (void)refresh {
#if TARGET_OS_OSX
  self.needsDisplay = YES;
#else
  [self setNeedsDisplay];
#endif
}

- (void)activate {
#if TARGET_OS_OSX
  [self.openGLContext makeCurrentContext];
#else
  [EAGLContext setCurrentContext:self.context];
#endif
}

- (void)dispose {
  [timer invalidate];
  timer = nil;
  if (renderer) {
    [self activate];
    gpu_renderer_destroy(renderer);
    renderer = NULL;
  }
  if (scene) {
    gpu_scene_destroy(scene);
    scene = NULL;
  }
  [_document close];
  width = height = quiet = 0;
  failed = NO;
}

- (void)dealloc {
  [self dispose];
}

- (void)setDocument:(ZXDocument *)document {
  if (_document == document) {
    return;
  }
  [self dispose];
  _document = document;
  if (document) {
    paint = zx_apple_paint();
    [self refresh];
  }
}

- (void)fail:(const char *)error {
  failed = YES;
  [timer invalidate];
  if (self.failure) {
    self.failure([NSString stringWithUTF8String:error] ?: @"Cannot display program");
  }
}

- (BOOL)send:(int)event x:(int)x y:(int)y text:(const char *)text {
  if (!_document || failed || !width) {
    return NO;
  }
  char error[1024] = {0};
  if (!zx_display_event(_document->runtime, event, x, y, text, &delay, error,
                        sizeof error)) {
    [self fail:error];
    return NO;
  }
  if (event != ZX_FRAME) {
    quiet = 0;
    [self refresh];
  }
  return YES;
}

- (void)drawRect:(CGRect)rect {
  if (!_document || failed) {
    return;
  }
  [timer invalidate];
  timer = nil;
  [self activate];
  CGSize size = self.bounds.size;
#if TARGET_OS_OSX
  CGSize pixels = [self convertRectToBacking:self.bounds].size;
#else
  [self bindDrawable];
  CGSize pixels = CGSizeMake(self.drawableWidth, self.drawableHeight);
#endif
  int w = lround(size.width), h = lround(size.height);
  if (w < 1 || h < 1 || pixels.width < 1 || pixels.height < 1) {
    return;
  }
  char error[512] = {0};
  if (!renderer) {
    renderer = gpu_renderer_create(NULL, error, sizeof error);
    if (!renderer) {
      [self fail:error];
      return;
    }
  }
  if (paint.output_width != pixels.width || paint.output_height != pixels.height) {
    paint.output_width = pixels.width;
    paint.output_height = pixels.height;
    paint.scale = pixels.width / size.width;
    dirty = YES;
    gpu_renderer_viewport(renderer, paint.output_width, paint.output_height);
  }
  if (width != w || height != h) {
    int event = width ? ZX_RESIZE : ZX_OPEN;
    width = w;
    height = h;
    if (event == ZX_OPEN && page) {
      [self fail:"Close the other graphical program first."];
      return;
    }
    density = paint.scale;
    if (![self send:event x:w y:h text:NULL]) {
      return;
    }
  }
  if (![self send:ZX_FRAME x:quiet y:0 text:NULL]) {
    return;
  }
  if (dirty && page) {
    GpuScene *next = gpu_scene_capture(page, &paint, error, sizeof error);
    if (!next) {
      [self fail:error];
      return;
    }
    if (scene) {
      gpu_scene_destroy(scene);
    }
    scene = next;
    dirty = NO;
    quiet = 0;
    hold = (GpuHold){0};
  } else if (quiet < 1000) {
    quiet++;
  }
  double now = zx_frame_clock();
  if (scene) {
    gpu_scene_move(scene, now, &hold);
    GLint target = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
    if (gpu_renderer_draw(renderer, scene, target, 1) < 0) {
      [self fail:gpu_renderer_error(renderer)];
      return;
    }
#if TARGET_OS_OSX
    [self.openGLContext flushBuffer];
#endif
    double next = gpu_scene_next_change(scene, &hold, now);
    if (isfinite(next) && (delay < 0 || next - now < delay)) {
      delay = fmax(0, next - now);
    }
  }
  if (delay >= 0) {
    __weak ZXSurface *weak = self;
    timer = [NSTimer scheduledTimerWithTimeInterval:fmax(1.0 / 60, delay / 1000.0)
                                            repeats:NO
                                              block:^(NSTimer *t) {
                                                [weak refresh];
                                              }];
  }
}

- (void)pointer:(int)event at:(CGPoint)p {
  if (event == ZX_PRESS) {
    start = p;
    dragged = NO;
  } else if (hypot(p.x - start.x, p.y - start.y) > 5) {
    dragged = YES;
  }
  if (event == ZX_RELEASE && !dragged) {
    event = ZX_TAP;
  }
  if (![self send:event
                x:lround(p.x)
                y:lround(p.y)
             text:TARGET_OS_OSX ? NULL : "touch"]) {
    return;
  }
#if !TARGET_OS_OSX
  if (event == ZX_TAP) {
    if (*zx_ui_focused_input()) {
      [self becomeFirstResponder];
    } else {
      [self resignFirstResponder];
    }
  }
#endif
}
#if TARGET_OS_OSX
- (BOOL)isFlipped {
  return YES;
}

- (BOOL)acceptsFirstResponder {
  return YES;
}

- (void)mouseDown:(NSEvent *)e {
  [self.window makeFirstResponder:self];
  [self pointer:ZX_PRESS at:[self convertPoint:e.locationInWindow fromView:nil]];
}

- (void)mouseDragged:(NSEvent *)e {
  [self pointer:ZX_MOVE at:[self convertPoint:e.locationInWindow fromView:nil]];
}

- (void)mouseUp:(NSEvent *)e {
  [self pointer:ZX_RELEASE at:[self convertPoint:e.locationInWindow fromView:nil]];
}

- (void)scrollWheel:(NSEvent *)e {
  double scale = e.hasPreciseScrollingDeltas ? -1 : -32;
  [self send:ZX_SCROLL
           x:lround(e.scrollingDeltaX * scale)
           y:lround(e.scrollingDeltaY * scale)
        text:NULL];
}

- (void)keyDown:(NSEvent *)e {
  NSString *chars = e.charactersIgnoringModifiers;
  if (!chars.length) {
    return;
  }
  int key = [chars characterAtIndex:0];
  switch (key) {
  case NSLeftArrowFunctionKey:
    key = 0xff51;
    break;
  case NSRightArrowFunctionKey:
    key = 0xff53;
    break;
  case NSUpArrowFunctionKey:
    key = 0xff52;
    break;
  case NSDownArrowFunctionKey:
    key = 0xff54;
    break;
  case NSDeleteFunctionKey:
    key = 0xffff;
    break;
  case 127:
    key = 0xff08;
    break;
  case 13:
    key = 0xff0d;
    break;
  case 9:
    key = 0xff09;
    break;
  case 27:
    key = 0xff1b;
    break;
  }
  NSEventModifierFlags flags = e.modifierFlags;
  modifiers = (flags & NSEventModifierFlagShift ? PlatformShift : 0) |
              (flags & (NSEventModifierFlagCommand | NSEventModifierFlagControl)
                   ? PlatformControl
                   : 0) |
              (flags & NSEventModifierFlagOption ? PlatformAlt : 0);
  [self send:ZX_KEY x:key y:0 text:key >= 0xff00 ? NULL : e.characters.UTF8String];
  modifiers = 0;
}
#else
- (void)touchesBegan:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
  [self pointer:ZX_PRESS at:[s.anyObject locationInView:self]];
}

- (void)touchesMoved:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
  [self pointer:ZX_MOVE at:[s.anyObject locationInView:self]];
}

- (void)touchesEnded:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
  [self pointer:ZX_RELEASE at:[s.anyObject locationInView:self]];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
  [self pointer:ZX_CANCEL at:[s.anyObject locationInView:self]];
}

- (BOOL)canBecomeFirstResponder {
  return YES;
}

- (BOOL)hasText {
  return *zx_ui_focused_input() != 0;
}

- (void)insertText:(NSString *)s {
  BOOL enter = [s isEqualToString:@"\n"];
  [self send:ZX_KEY x:enter ? 0xff0d : 0 y:0 text:enter ? NULL : s.UTF8String];
}

- (void)deleteBackward {
  [self send:ZX_KEY x:0xff08 y:0 text:NULL];
}
#endif
@end
