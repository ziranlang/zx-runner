#include "console.h"
#include "platform/posix/image.h"
#include <stdio.h>
#include <stdlib.h>
#include "platform/launch_args.h"

int main(int argc, char **argv) {
  ZxLaunchArgs launch = zx_launch_args(argc, argv);
  if (launch.consumed < 0 || argc != 2 + launch.consumed) {
    fputs("Usage: zx-console [--exports | --call name JSON-array] program.zx\n",
          stderr);
    return 2;
  }
  size_t size;
  const char *path = argv[argc - 1];
  void *bytes = zx_posix_map_file(open(path, O_RDONLY), path, &size);
  char error[1024];
  char *json;
  int ok = zx_run_console(bytes, size, launch.list, launch.name, launch.arguments,
                          &json, NULL, NULL, NULL, error, sizeof error);
  if (json) {
    puts(json);
    free(json);
  }
  munmap(bytes, size);
  if (!ok) {
    fprintf(stderr, "%s\n", error);
  }
  return !ok;
}
