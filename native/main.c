#include "console.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv) {
  if (argc != 2) {
    fputs("Usage: zx-console program.zx\n", stderr);
    return 2;
  }
  int file = open(argv[1], O_RDONLY);
  struct stat info;
  if (file < 0 || fstat(file, &info)) {
    perror(argv[1]);
    return 1;
  }
  if (!S_ISREG(info.st_mode) || info.st_size <= 0 ||
      (off_t)(size_t)info.st_size != info.st_size) {
    fputs("Expected a nonempty ZX file\n", stderr);
    close(file);
    return 1;
  }
  size_t size = (size_t)info.st_size;
  void *bytes = mmap(NULL, size, PROT_READ, MAP_PRIVATE, file, 0);
  close(file);
  if (bytes == MAP_FAILED) {
    perror(argv[1]);
    return 1;
  }
  char error[1024];
  int ok = zx_run_console(bytes, size, NULL, NULL, error, sizeof error);
  munmap(bytes, size);
  if (!ok) {
    fprintf(stderr, "%s\n", error);
  }
  return !ok;
}
