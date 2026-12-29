/* Run with a fresh private ZIRAN_APPS_ROOT and a large ZX image with builtins. */
#include "platform/image.h"
#include "zx/runtime.h"
#include "zx/sha256.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Visits {
  uint64_t *items;
  size_t count, capacity;
};

static void collect(void *host, const ZxRuntime *runtime, uint32_t op, uint32_t id) {
  (void)runtime;
  struct Visits *visits = host;
  if (visits->count == visits->capacity) {
    visits->capacity = visits->capacity ? visits->capacity * 2 : 64;
    visits->items = realloc(visits->items, visits->capacity * sizeof *visits->items);
    assert(visits->items);
  }
  visits->items[visits->count++] = ((uint64_t)op << 32) | id;
}

int main(int argc, char **argv) {
  assert(argc == 2 && getenv("ZIRAN_APPS_ROOT"));
  struct Visits reference = {0};
  for (int pass = 0; pass < 4; pass++) {
    ZxRuntime r = {0};
    struct Visits current = {0};
    ZxImageBindings bindings = {&current, collect};
    zx_load_image_file(&r, argv[1], &bindings);
    char digest[65], key[96], index[65];
    zx_sha256_hex((const char *)r.program.mapped, r.program.mapped_size, digest);
    snprintf(key, sizeof key, "ziran-builtins-1:%s", digest);
    zx_sha256_hex(key, strlen(key), index);
    size_t count = r.program.function_count / 8 + 1, size = 0;
    unsigned char *bits = zx_digest_index(index, count, &size);
    assert(bits && size == count);
    size_t marked = 0;
    for (uint32_t i = 0; i < r.program.function_count; i++) {
      marked += (bits[i / 8] >> (i % 8)) & 1;
    }
    assert(marked && marked < r.program.function_count);
    if (!pass) {
      reference = current;
      printf("%zu ordered visits, %zu marked functions of %u\n", current.count, marked,
             r.program.function_count);
    } else {
      assert(current.count == reference.count);
      assert(!memcmp(current.items, reference.items,
                     current.count * sizeof *current.items));
      free(current.items);
    }
    /* A short index must be ignored and rebuilt even with a valid checksum. */
    if (pass == 1) {
      assert(count > 1);
      zx_digest_record_index(index, bits, count - 1);
    }
    free(bits);
    zx_dispose(&r);
  }
  free(reference.items);
  return 0;
}
