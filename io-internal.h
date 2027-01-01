#ifndef ZIRAN_PROCESS_IO_INTERNAL_H
#define ZIRAN_PROCESS_IO_INTERNAL_H
#include "zx/runtime.h"
#include "zx/numeric_views.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROCESS_IO_LIMIT (16 * 1024 * 1024)

static inline _Noreturn void io_fail(ZxRuntime *r, const char *operation,
                                     const char *message) {
  char text[512];
  snprintf(text, sizeof text, "process.%s: %s", operation, message);
  zx_throw(r, zx_utf8(r, text));
}

static inline _Noreturn void io_errno(ZxRuntime *r, const char *operation, int error) {
  io_fail(r, operation, strerror(error));
}

static inline char *io_string(ZxRuntime *r, const ZxValue *args, size_t count,
                              size_t index, const char *operation) {
  size_t length;
  char *text = zx_check_string(r, args, count, index, &length, operation);
  if (!length || length > 4096 || memchr(text, 0, length)) {
    free(text);
    io_fail(r, operation, "expected a nonempty path without NUL, at most 4096 bytes");
  }
  return text;
}

static inline size_t io_limit(ZxRuntime *r, const ZxValue *args, size_t count,
                              size_t index, const char *operation, double maximum) {
  if (count <= index || args[index].type != ZX_NUMBER ||
      !isfinite(args[index].number) || args[index].number < 0 ||
      args[index].number > maximum || args[index].number > (double)SIZE_MAX ||
      floor(args[index].number) != args[index].number) {
    io_fail(r, operation, "invalid integer limit");
  }
  return (size_t)args[index].number;
}

static inline int io_follow(ZxRuntime *r, const ZxValue *args, size_t count,
                            size_t index, const char *operation) {
  if (count <= index || args[index].type == ZX_VOID) {
    return 0;
  }
  if (args[index].type != ZX_BOOLEAN) {
    io_fail(r, operation, "followLinks must be boolean");
  }
  return args[index].number != 0;
}

static inline void io_bind(ZxRuntime *r, ZxValue methods, const char *name,
                           ZxNative function) {
  zx_set(r, methods, zx_utf8(r, name), zx_native_closure(r, function, NULL, 0));
}

void zx_process_files_register(ZxRuntime *r);
void zx_process_folders_register(ZxRuntime *r);
void zx_process_console_register(ZxRuntime *r);
void zx_process_capture_register(ZxRuntime *r);
#endif
