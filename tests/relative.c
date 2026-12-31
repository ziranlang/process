#include "../relative.h"
#include <assert.h>

static void check(const char *from, const char *to, const char *want) {
  unsigned char buf[64];
  for (size_t cap = 0; cap < sizeof buf; cap++) {
    memset(buf, 0xab, sizeof buf);
    size_t n =
        zx_path_relative_lexical((const unsigned char *)from, strlen(from),
                                 (const unsigned char *)to, strlen(to), buf, cap);
    assert(n == (want ? strlen(want) : SIZE_MAX));
    assert(buf[cap] == 0xab);
    if (n <= cap) {
      assert(!memcmp(buf, want, n));
    }
  }
}

int main(void) {
  check("/a/b", "/a", "..");
  check("/a/b", "/a/beta", "../beta");
  check("/a/.///b", "/a/b/./", "");
  check("/a/b/c", "/a/../\xff", "../../../\xff");
  check("/a/..", "/a/x", NULL);
  check("/a/../b", "/a/../c", "../c");
  check("/", "/", "");
  check("/", "x", NULL);
  check("", "/", NULL);
}
