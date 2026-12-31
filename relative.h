#ifndef ZIRAN_PROCESS_RELATIVE_H
#define ZIRAN_PROCESS_RELATIVE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Scan absolute POSIX paths without resolving symlinks or cancelling '..'. */
typedef struct {
  const unsigned char *bytes;
  size_t length, at;
} ZxPathCursor;

static inline size_t zx_path_next_part(ZxPathCursor *path) {
  while (path->at < path->length) {
    size_t start = path->at;
    while (path->at < path->length && path->bytes[path->at] != '/') {
      path->at++;
    }
    size_t n = path->at - start;
    if (n && !(n == 1 && path->bytes[start] == '.')) {
      return n;
    }
    if (path->at < path->length) {
      path->at++;
    }
  }
  return 0;
}

/* Return required bytes, excluding any terminator. SIZE_MAX means non-absolute
 * inputs, an ambiguous first divergent parent in the base, or overflow. A short
 * buffer may contain a prefix. Inputs and output must not overlap. */
static inline size_t zx_path_relative_lexical(const unsigned char *from,
                                              size_t from_len, const unsigned char *to,
                                              size_t to_len, unsigned char *out,
                                              size_t capacity) {
  if (!from_len || !to_len || from[0] != '/' || to[0] != '/') {
    return SIZE_MAX;
  }
  ZxPathCursor base = {from, from_len, 0}, target = {to, to_len, 0};
  size_t a, b;
  do {
    a = zx_path_next_part(&base);
    b = zx_path_next_part(&target);
  } while (a && a == b && !memcmp(from + base.at - a, to + target.at - b, a));
  if (b && a == 2 && !memcmp(from + base.at - a, "..", 2)) {
    return SIZE_MAX;
  }
  size_t used = 0;
  while (a || b) {
    const unsigned char *part = a ? (const unsigned char *)".." : to + target.at - b;
    size_t n = a ? 2 : b;
    if (n >= SIZE_MAX - used - (used != 0)) {
      return SIZE_MAX;
    }
    if (used + (used != 0) + n <= capacity) {
      if (used) {
        out[used] = '/';
      }
      memcpy(out + used + (used != 0), part, n);
    }
    used += (used != 0) + n;
    if (a) {
      a = zx_path_next_part(&base);
    } else {
      b = zx_path_next_part(&target);
    }
  }
  return used;
}

#endif
