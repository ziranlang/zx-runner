/* Run with a ZX image of at least 256 KiB with builtins, and a path for what is kept.
 */
#include "platform/image.h"
#include "zx/opcodes.h"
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
  assert(argc == 3);
  struct Visits reference = {0};
  for (int pass = 0; pass < 4; pass++) {
    ZxRuntime r = {0};
    struct Visits current = {0};
    ZxImageBindings bindings = {&current, collect};
    zx_kept_place(argv[2]);
    zx_load_image_file(&r, argv[1], &bindings);
    char digest[65];
    zx_sha256_hex((const char *)r.program.mapped, r.program.mapped_size, digest);
    size_t size = 0;
    uint32_t *ids = (void *)zx_kept_read("builtins", digest, 1 << 16, &size);
    assert(ids && size && size % sizeof *ids == 0);
    size_t count = size / sizeof *ids;
    /* Each builtin comes once, after the imports and in the order of the list. */
    assert(current.count >= count);
    for (size_t i = 0; i < count; i++) {
      assert(current.items[current.count - count + i] ==
             ((uint64_t)ZX_OP_BUILTIN << 32 | ids[i]));
      for (size_t j = 0; j < i; j++) {
        assert(ids[i] != ids[j]);
      }
    }
    if (!pass) {
      reference = current;
      printf("%zu visits, %zu builtins\n", current.count, count);
    } else {
      assert(current.count == reference.count);
      assert(!memcmp(current.items, reference.items,
                     current.count * sizeof *current.items));
      free(current.items);
    }
    free(ids);
    zx_dispose(&r);
  }
  free(reference.items);
  return 0;
}
