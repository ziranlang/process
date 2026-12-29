#ifndef ZIRAN_PROCESS_CHILD_HOST_H
#define ZIRAN_PROCESS_CHILD_HOST_H
#include "child-ops.h"
#include <signal.h>

static char **child_words(ZxRuntime *r, ZxValue words) {
  if (words.type != ZX_ARRAY) {
    return NULL;
  }
  size_t n = words.heap->length;
  char **result = calloc(n + 1, sizeof *result);
  if (!result) {
    return NULL;
  }
  for (size_t i = 0; i < n; i++) {
    ZxValue value = words.heap->items[i];
    size_t size = 0;
    if (value.type != ZX_STRING || !(result[i] = zx_to_utf8_bytes(r, value, &size)) ||
        strlen(result[i]) != size) {
      process_free_words(result);
      return NULL;
    }
  }
  return result;
}

static ZxValue child_request(ZxRuntime *r, ZxValue request, const char *operation) {
  int value = 0, error = EINVAL;
  if (!strcmp(operation, "breakpoint")) {
    error = raise(SIGTRAP) ? errno : 0;
  } else if (!strcmp(operation, "start")) {
    char *path = file_text(r, request, "path"), *cwd = file_text(r, request, "cwd");
    char **args = child_words(r, zx_get(r, request, zx_utf8(r, "args")));
    char **env = child_words(r, zx_get(r, request, zx_utf8(r, "env")));
    error = process_launch(path, args, env, cwd, &value);
    process_free_words(args);
    process_free_words(env);
    free(path);
    free(cwd);
  } else if (!strcmp(operation, "wait")) {
    double pid = file_number(r, request, "pid", -1);
    if (pid > 0 && pid <= INT_MAX && pid == floor(pid)) {
      error = process_reap((int)pid, &value);
    }
  }
  ZxValue reply[] = {zx_number(error), zx_number(value)};
  return zx_array(r, reply, error ? 1 : 2);
}
#endif
