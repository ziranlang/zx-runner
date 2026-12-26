#include "console.h"
#include "platform/posix/image.h"
#include <stdio.h>

int main(int argc, char **argv) {
  if (argc != 2) {
    fputs("Usage: zx-console program.zx\n", stderr);
    return 2;
  }
  size_t size;
  void *bytes = zx_posix_map_file(open(argv[1], O_RDONLY), argv[1], &size);
  char error[1024];
  int ok = zx_run_console(bytes, size, NULL, NULL, error, sizeof error);
  munmap(bytes, size);
  if (!ok) {
    fprintf(stderr, "%s\n", error);
  }
  return !ok;
}
