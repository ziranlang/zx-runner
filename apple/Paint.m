#import <Accelerate/Accelerate.h>
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include "platform/gpu/controls.h"
#include "platform/gpu/rgba.h"
#include "ui/image_draw.h"
#include "ui/text_input.h"

static CTFontRef fontFor(float size, int weight, int italic) {
  CTFontRef font =
      CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, fmax(1, size), NULL);
  CTFontSymbolicTraits traits = (weight == 1 || weight >= 60 ? kCTFontBoldTrait : 0) |
                                (italic ? kCTFontItalicTrait : 0);
  if (traits) {
    CTFontRef styled =
        CTFontCreateCopyWithSymbolicTraits(font, 0, NULL, traits, traits);
    if (styled) {
      CFRelease(font);
      font = styled;
    }
  }
  return font;
}

static CTLineRef lineFor(float size, int weight, int italic, float spacing,
                         const char *value) {
  CTFontRef font = fontFor(size, weight, italic);
  NSDictionary *attrs = @{
    (__bridge NSString *)kCTFontAttributeName : (__bridge id)font,
    (__bridge NSString *)kCTKernAttributeName : @(spacing)
  };
  CFRelease(font);
  NSAttributedString *s = [[NSAttributedString alloc]
      initWithString:([NSString stringWithUTF8String:value] ?: @"")
          attributes:attrs];
  return CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)s);
}

void platform_use_fonts(const App *a) {
  (void)a;
}

PlatformFontMetrics platform_font_metrics(int font, float size, int weight,
                                          int italic) {
  CTFontRef f = fontFor(size, weight, italic);
  int ascent = ceil(CTFontGetAscent(f));
  PlatformFontMetrics m = {ascent, ascent, ceil(CTFontGetDescent(f)),
                           ceil(CTFontGetLeading(f))};
  CFRelease(f);
  return m;
}

int platform_text_height(int font, float size, int weight, int italic) {
  PlatformFontMetrics m = platform_font_metrics(font, size, weight, italic);
  return m.ascent + m.descent + m.gap;
}

int platform_text_width(int font, float size, int weight, int italic, float spacing,
                        const char *s) {
  if (!s || !*s) {
    return 0;
  }
  CTLineRef line = lineFor(size, weight, italic, spacing, s);
  double width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
  CFRelease(line);
  return (int)fmin(INT_MAX, ceil(width));
}

static int text(void *u, GpuBuilder *b, const AppText *t) {
  if (!t->text || !*t->text) {
    return 1;
  }
  char *masked = t->password ? text_input_mask(t->text) : NULL;
  if (t->password && !masked) {
    return 0;
  }
  CTLineRef line =
      lineFor(t->size, t->weight, t->italic, t->letter_spacing, masked ?: t->text);
  free(masked);
  PlatformFontMetrics m = platform_font_metrics(t->font, t->size, t->weight, t->italic);
  double width = CTLineGetTypographicBounds(line, NULL, NULL, NULL),
         scale = gpu_builder_scale(b);
  CGRect ink = CTLineGetBoundsWithOptions(line, kCTLineBoundsUseGlyphPathBounds);
  double left = floor(fmin(0, CGRectGetMinX(ink))) - 1,
         top = ceil(fmax(m.ascent, CGRectGetMaxY(ink))) + 1;
  double w = ceil((fmax(width, CGRectGetMaxX(ink)) - left + 1) * scale),
         h = ceil((top - fmin(-m.descent, CGRectGetMinY(ink)) + 1) * scale);
  if (!(w > 0 && h > 0 && w <= 16384 && h <= 16384 && w * h <= 16777216)) {
    CFRelease(line);
    return 0;
  }
  unsigned char *data = calloc((size_t)w, (size_t)h);
  CGContextRef ctx =
      data ? CGBitmapContextCreate(data, w, h, 8, w, NULL, kCGImageAlphaOnly) : NULL;
  if (!ctx) {
    free(data);
    CFRelease(line);
    return 0;
  }
  CGContextScaleCTM(ctx, scale, scale);
  CGContextSetTextPosition(ctx, -left, h / scale - top);
  CTLineDraw(line, ctx);
  CGContextRelease(ctx);
  CFRelease(line);
  GpuImage *mask = gpu_image_take(data, w, h, GPU_MASK);
  if (!mask) {
    return 0;
  }
  AppClip clip = {t->clip_x, t->clip_y, t->clip_w, t->clip_h};
  int ok = clip.w <= 0 || gpu_builder_push(b, NULL, &clip);
  if (ok) {
    ok = gpu_builder_glyph_image(b, mask, t->x + left, t->y + m.ascent - top, w / scale,
                                 h / scale, t->color, 0, 0, 1, 1);
    if (clip.w > 0) {
      gpu_builder_pop(b);
    }
  }
  gpu_image_release(mask);
  return ok && gpu_text_decoration(b, t, m.ascent, m.descent, width);
}

static GpuImage *decode(const AppImage *img) {
  int w, h;
  unsigned char *raw = gpu_decode_rgba(img, &w, &h);
  if (raw) {
    return gpu_image_take(raw, w, h, GPU_COLOR);
  }
  NSData *bytes = [NSData dataWithBytesNoCopy:(void *)img->bytes
                                       length:img->length
                                 freeWhenDone:NO];
  CGImageSourceRef source =
      CGImageSourceCreateWithData((__bridge CFDataRef)bytes, NULL);
  if (!source) {
    return NULL;
  }
  CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, NULL);
  CFRelease(source);
  if (!image) {
    return NULL;
  }
  size_t width = CGImageGetWidth(image), height = CGImageGetHeight(image);
  if (!width || !height || width > 16384 || height > 16384 ||
      width * height > 16777216) {
    CGImageRelease(image);
    return NULL;
  }
  unsigned char *pixels = calloc(width * height, 4);
  CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
  CGContextRef ctx = pixels
                         ? CGBitmapContextCreate(
                               pixels, width, height, 8, width * 4, rgb,
                               kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big)
                         : NULL;
  CGColorSpaceRelease(rgb);
  if (!ctx) {
    free(pixels);
    CGImageRelease(image);
    return NULL;
  }
  CGContextDrawImage(ctx, CGRectMake(0, 0, width, height), image);
  CGContextRelease(ctx);
  CGImageRelease(image);
  vImage_Buffer buffer = {pixels, height, width, width * 4};
  if (vImageUnpremultiplyData_RGBA8888(&buffer, &buffer, kvImageNoFlags) !=
      kvImageNoError) {
    free(pixels);
    return NULL;
  }
  return gpu_image_take(pixels, width, height, GPU_COLOR);
}

static int picture(void *user, GpuBuilder *b, const AppImage *source) {
  AppImage img = *source;
  if (!app_load_image(&img)) {
    return 1;
  }
  GpuImage *pixels = decode(&img);
  if (!pixels) {
    return 1;
  }
  int ok = image_draw(b, pixels, &img);
  gpu_image_release(pixels);
  return ok;
}

static int box(void *u, GpuBuilder *b, const AppRect *r) {
  return gpu_control_box(text, u, b, r);
}

static int button(void *u, GpuBuilder *b, const AppButton *r) {
  return gpu_control_button(text, u, b, r);
}

static int editor(void *u, GpuBuilder *b, const AppEditor *e) {
  return gpu_editor_paint(u, b, e, text);
}

GpuCapture zx_apple_paint(void) {
  app_theme_text = gpu_control_text;
  return (GpuCapture){
      .text = text, .image = picture, .box = box, .button = button, .editor = editor};
}
