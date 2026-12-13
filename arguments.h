#ifndef ZIRAN_PROCESS_ARGUMENTS_H
#define ZIRAN_PROCESS_ARGUMENTS_H

#include "zx/runtime.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

/* Splits NUL-ended words, the layout of /proc/self/cmdline. Every word,
   including an empty one, ends with a NUL. */
static ZxValue process_words(ZxRuntime *r, const char *bytes, size_t size) {
  ZxValue result = zx_array(r, NULL, 0);
  size_t start = 0, used = 0;
  for (size_t at = 0; at <= size; at++) {
    if (at == size ? at > start : bytes[at] == 0) {
      zx_set(r, result, zx_number((double)used++),
             zx_utf8_bytes(r, bytes + start, at - start));
      start = at + 1;
    }
  }
  return result;
}

#ifndef __EMSCRIPTEN__
static ZxValue process_arguments(ZxRuntime *r) {
  ZxValue result = zx_array(r, NULL, 0);
  int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return result;
  }
  size_t size = 0, capacity = 4096;
  char *bytes = malloc(capacity);
  while (bytes) {
    if (size == capacity) {
      char *grown = capacity > SIZE_MAX / 2 ? NULL : realloc(bytes, capacity * 2);
      if (!grown) {
        free(bytes);
        bytes = NULL;
        break;
      }
      bytes = grown;
      capacity *= 2;
    }
    ssize_t got = read(fd, bytes + size, capacity - size);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      break;
    }
    size += (size_t)got;
  }
  close(fd);
  if (!bytes) {
    return result;
  }
  result = process_words(r, bytes, size);
  free(bytes);
  return result;
}
#endif

#endif
