#ifndef ZIRAN_ZX_HOT_CODE_H
#define ZIRAN_ZX_HOT_CODE_H
#include "runtime.h"

/* `ziran run` starts a program at once and compiles its busiest functions while
 * it runs. COMPILER builds them from the image in descriptor IMAGE, a few at a time,
 * into PLACE.so, PLACE.so.1 and so on. When nothing new is busy, one PLACE.so of them
 * all takes their place. Later runs of the same image load it at the start. Without a
 * PLACE the libraries are gone when the program ends. DIGEST names the image, and KEY
 * also the runner and the compilers, in PLACE.so.from. The runtime must hold the image
 * already. ZIRAN_HOT_CODE names the seconds of computing before the first look, or 0 to
 * interpret everything.
 *
 * Launches that are over sooner add up in PLACE.so.seen, with the functions they used.
 * The one that completes the time leaves the compiler running for the next ones. */
void zx_hot_code_begin(ZxRuntime *, int image, const char *digest, const char *place,
                       const char *key, const char *compiler);
/* Call when the program has ended, before disposing of the runtime. */
void zx_hot_code_end(void);
#endif
