#ifndef ZIRAN_HOST_BINDINGS_H
#define ZIRAN_HOST_BINDINGS_H
#include "heap.h"
#include "opcodes.h"
#include <stddef.h>

/* NAME is this ASCII text. */
static inline int zx_name_is(const ZxHeap *name, const char *text) {
  size_t i = 0;
  while (i < name->length && text[i] && name->text[i] == (unsigned char)text[i]) {
    i++;
  }
  return i == name->length && !text[i];
}

/* A graphical application can refer to these host operations behind a
 * platform check. Keep the list exact, including for cold imports. */
static inline int zx_window_binding(const ZxHeap *name) {
  return zx_name_is(name, "window.tilt") ||
         zx_name_is(name, "window.accessibilityEnabled") ||
         zx_name_is(name, "window.pictureInPictureAvailable") ||
         zx_name_is(name, "window.pictureInPicture") ||
         zx_name_is(name, "window.enterPictureInPicture") ||
         zx_name_is(name, "window.backgroundPlayback") ||
         zx_name_is(name, "window.keepScreenOn") ||
         zx_name_is(name, "window.detachPopover") ||
         zx_name_is(name, "window.control") ||
         zx_name_is(name, "window.textSize");
}

/* Both the packager and standalone image loader must leave host operations
 * to the platform host. They never require a module provider library. */
/* The HTML document of a page. A runner with a document platform serves it;
 * the POSIX runner loads it from zx-html.so beside itself. */
static inline int zx_html_binding(const ZxHeap *name) {
  return zx_name_is(name, "html.document");
}

/* Whether the first of LENGTH instructions only asks if the program shows a page:
 * html.document, called at once with an operand. That uses nothing of a document. */
static inline int zx_page_question(const ZxProgram *p, const ZxInstruction *code,
                                   uint32_t length) {
  return length > 1 && code->op == ZX_OP_NATIVE && code[1].op == ZX_OP_CALL &&
         code[1].count == 3 && code[1].args[1] == code->args[0] &&
         zx_html_binding(p->strings[code->args[1]].heap);
}

static inline int zx_host_binding(const ZxHeap *name) {
  return zx_window_binding(name) || zx_html_binding(name) ||
         zx_name_is(name, "platform.tk") ||
         zx_name_is(name, "platform.linux.syscall") ||
         zx_name_is(name, "platform.linux.abi");
}

/* The native installed-app registry handles this string service directly,
 * without registering a provider library. */
static inline int zx_apps_binding(const ZxHeap *name) {
  return zx_name_is(name, "apps");
}
#endif
