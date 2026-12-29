/* Synchronous descriptor operations absent from node:fs. */
#define _GNU_SOURCE 1
#include "descriptor-ops.h"
#include "child-ops.h"
#include <node_api.h>
#include <stdlib.h>
#include <string.h>

static napi_value reply(napi_env env, int status, int *values, size_t count) {
  napi_value out, value;
  napi_create_array_with_length(env, status ? 1 : count + 1, &out);
  napi_create_int32(env, status, &value);
  napi_set_element(env, out, 0, value);
  for (size_t i = 0; !status && i < count; i++) {
    napi_create_int32(env, values[i], &value);
    napi_set_element(env, out, i + 1, value);
  }
  return out;
}

static napi_value pipe_pair(napi_env env, napi_callback_info info) {
  (void)info;
  int ends[2];
  int code = process_pipe(ends) ? errno : 0;
  return reply(env, code, ends, 2);
}

static napi_value beneath(napi_env env, napi_callback_info info) {
  napi_value args[2];
  size_t count = 2, size;
  int32_t fd;
  if (napi_get_cb_info(env, info, &count, args, NULL, NULL) != napi_ok || count != 2 ||
      napi_get_value_int32(env, args[0], &fd) != napi_ok || fd < 0 ||
      napi_get_value_string_utf8(env, args[1], NULL, 0, &size) != napi_ok ||
      size >= 4096) {
    return reply(env, EINVAL, NULL, 0);
  }
  char path[4096];
  if (napi_get_value_string_utf8(env, args[1], path, sizeof path, &size) != napi_ok ||
      memchr(path, 0, size)) {
    return reply(env, EINVAL, NULL, 0);
  }
  int result = process_open_beneath(fd, path);
  return reply(env, result < 0 ? errno : 0, &result, 1);
}

static char *word(napi_env env, napi_value v) {
  size_t n;
  if (napi_get_value_string_utf8(env, v, NULL, 0, &n) != napi_ok) {
    return NULL;
  }
  char *text = malloc(n + 1);
  if (!text || napi_get_value_string_utf8(env, v, text, n + 1, &n) != napi_ok ||
      strlen(text) != n) {
    free(text);
    return NULL;
  }
  return text;
}

static char **words(napi_env env, napi_value list) {
  uint32_t count;
  if (napi_get_array_length(env, list, &count) != napi_ok) {
    return NULL;
  }
  char **out = calloc((size_t)count + 1, sizeof *out);
  if (!out) {
    return NULL;
  }
  for (uint32_t i = 0; i < count; i++) {
    napi_value item;
    if (napi_get_element(env, list, i, &item) != napi_ok ||
        !(out[i] = word(env, item))) {
      process_free_words(out);
      return NULL;
    }
  }
  return out;
}

static napi_value start_child(napi_env env, napi_callback_info info) {
  void *children;
  size_t n = 4;
  napi_value v[4];
  if (napi_get_cb_info(env, info, &n, v, NULL, &children) != napi_ok || n != 4) {
    return reply(env, EINVAL, NULL, 0);
  }
  char *path = word(env, v[0]), *cwd = word(env, v[3]);
  char **args = words(env, v[1]), **vars = words(env, v[2]);
  int pid = 0;
  int code = process_launch(children, path, args, vars, cwd, &pid);
  free(path);
  free(cwd);
  process_free_words(args);
  process_free_words(vars);
  return reply(env, code, &pid, 1);
}

static napi_value wait_child(napi_env env, napi_callback_info info) {
  void *children;
  size_t n = 1;
  napi_value v;
  int32_t pid;
  if (napi_get_cb_info(env, info, &n, &v, NULL, &children) != napi_ok || n != 1 ||
      napi_get_value_int32(env, v, &pid) != napi_ok) {
    return reply(env, EINVAL, NULL, 0);
  }
  int status = 0;
  int code = process_reap(children, pid, &status);
  return reply(env, code, &status, 1);
}

NAPI_MODULE_INIT() {
  ProcessChildren *children = calloc(1, sizeof *children);
  if (!children ||
      napi_add_env_cleanup_hook(env, process_children_close, children) != napi_ok) {
    free(children);
    napi_throw_error(env, NULL, "cannot initialize process child table");
    return NULL;
  }
  napi_property_descriptor functions[] = {
      {.utf8name = "start", .method = start_child, .data = children},
      {.utf8name = "wait", .method = wait_child, .data = children},
      {.utf8name = "pipe", .method = pipe_pair},
      {.utf8name = "beneath", .method = beneath}};
  napi_define_properties(env, exports, 4, functions);
  return exports;
}
