/* Compare the loader's byte names with unaligned UTF-16 spans. */
#include "../src/zx/host_bindings.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>

static int scalar(const ZxHeap *name, const char *text) {
  size_t i = 0;
  while (i < name->length && text[i] && name->text[i] == (unsigned char)text[i]) {
    i++;
  }
  return i == name->length && !text[i];
}

static volatile int hits;

int main(void) {
  uint16_t app[] = {'a', 'p', 'p', 's'};
  ZxHeap short_name = {.text = app, .length = 4};
  assert(zx_apps_binding(&short_name));
  short_name.length--;
  assert(!zx_apps_binding(&short_name));
  uint16_t words[150];
  char bytes[150];
  for (int offset = 0; offset < 8; offset++) {
    for (int n = 0; n <= 128; n++) {
      ZxHeap h = {.text = words + offset, .length = n};
      char *s = bytes + offset;
      for (int i = 0; i < n; i++) {
        h.text[i] = (unsigned char)(s[i] = (char)(1 + (i * 101) % 255));
      }
      s[n] = 0;
      assert(zx_name_is(&h, s));
      for (int i = 0; i < n; i++) {
        h.text[i] += 256;
        assert(!zx_name_is(&h, s));
        h.text[i] -= 256;
        char saved = s[i];
        s[i] = 0;
        assert(!zx_name_is(&h, s));
        s[i] = saved;
      }
      s[n] = 'x';
      s[n + 1] = 0;
      assert(!zx_name_is(&h, s));
    }
  }
  const char *name = "window.pictureInPictureAvailable";
  ZxHeap h = {.text = words, .length = strlen(name)};
  for (size_t i = 0; i < h.length; i++) {
    words[i] = name[i];
  }
  assert(zx_host_binding(&h));
  clock_t start = clock();
  for (int i = 0; i < 2000000; i++) {
    __asm__ volatile("" ::: "memory");
    hits += scalar(&h, name);
  }
  clock_t mid = clock();
  for (int i = 0; i < 2000000; i++) {
    __asm__ volatile("" ::: "memory");
    hits += zx_name_is(&h, name);
  }
  assert(hits == 4000000);
  printf("Host name comparisons passed. Scalar %.2f, runner %.2f ns/call\n",
         500.0 * (mid - start) / CLOCKS_PER_SEC,
         500.0 * (clock() - mid) / CLOCKS_PER_SEC);
}
