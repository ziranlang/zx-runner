#ifndef ZIRAN_RUN_CONFIG_H
#define ZIRAN_RUN_CONFIG_H

/* POSIX direct launch from an inherited image with standard providers.
 * argv[0] names the app. All subsequent arguments belong to it. */
#define ZIRAN_RUN_IMAGE_FD "ZIRAN_RUN_IMAGE_FD"

/* Launch configuration through a descriptor: the compiler CLI hands the
 * runner a memfd with {root, libraries, imageFd, imageDigest, kept} and, where it can
 * compile the busiest functions of a running program, hotCode: {digest, key, compiler}.
 * imageDigest is the SHA-256 of the image, or empty where the CLI has not made
 * it. kept is the place for what launches find out (see src/platform/image.h), if the
 * program has one. */
#define ZIRAN_RUN_CONFIG_FD "ZIRAN_RUN_CONFIG_FD"

/* Launch configuration through a file: packaged hosts point the runner at
 * {root, image, libraries} on disk with paths relative to the file. */
#define ZIRAN_RUN_CONFIG "ZIRAN_RUN_CONFIG"

/* Set by zx_embed_start or the --embed-parent runner option: the runner
 * opens undecorated, reparents into this X11 window, fills it and exits
 * when the window is destroyed. */
#define ZIRAN_EMBED_PARENT "ZIRAN_EMBED_PARENT"

#endif
