#ifndef ZIRAN_PROCESS_CHILD_HOST_H
#define ZIRAN_PROCESS_CHILD_HOST_H
#include "child-ops.h"
#include "spawn-host.h"
#include "child-poll.h"
#include "child-signal.h"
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

static ZxValue child_request(ZxRuntime *r, ProcessChildren *children, ZxValue request,
                             const char *operation) {
  int value = 0, error = EINVAL;
  if (!strcmp(operation, "breakpoint")) {
    error = raise(SIGTRAP) ? errno : 0;
  } else if (!strcmp(operation, "signal")) {
    int target, number;
    if (!spawn_integer(r, request, "target", &target) &&
        !spawn_integer(r, request, "signal", &number)) {
      error = process_signal(children, target, number);
    }
  } else if (!strcmp(operation, "pidfd_close")) {
    error = child_pidfd_close(r, children, request);
  } else if (!strcmp(operation, "pipe") || !strcmp(operation, "pidfd_open") ||
             !strcmp(operation, "poll")) {
    ZxValue reply[] = {zx_number(0), zx_void()};
    if (!strcmp(operation, "pipe")) {
      error = spawn_pipe_call(r, request, &reply[1]);
    } else if (!strcmp(operation, "poll")) {
      error = child_poll_wait(r, children, request, &reply[1]);
    } else {
      error = child_pidfd_open(r, children, request, &reply[1]);
    }
    reply[0] = zx_number(error);
    return zx_array(r, reply, error ? 1 : 2);
  } else if (!strcmp(operation, "start") || !strcmp(operation, "spawn")) {
    char *path = file_text(r, request, "path"), *cwd = file_text(r, request, "cwd");
    char **args = child_words(r, zx_get(r, request, zx_utf8(r, "args")));
    char **env = child_words(r, zx_get(r, request, zx_utf8(r, "env")));
    error = !strcmp(operation, "spawn")
                ? spawn_request(r, children, request, path, args, env, &value)
                : process_launch(children, path, args, env, cwd, &value);
    process_free_words(args);
    process_free_words(env);
    free(path);
    free(cwd);
  } else if (!strcmp(operation, "wait") || !strcmp(operation, "waitpid")) {
    int raw = !strcmp(operation, "waitpid");
    double pid = file_number(r, request, "pid", NAN);
    double options = raw ? file_number(r, request, "options", NAN) : 0;
    if (pid >= (raw ? INT_MIN : 1) && pid <= INT_MAX && pid == floor(pid) &&
        options >= 0 && options <= INT_MAX && options == floor(options)) {
      if (!raw) {
        error = process_reap(children, (int)pid, &value);
      } else {
        int status = 0;
        value = process_wait(children, (int)pid, &status, (int)options);
        if (value >= 0) {
          ZxValue reply[] = {zx_number(0), zx_number(value), zx_number(status)};
          return zx_array(r, reply, 3);
        }
        error = errno;
      }
    }
  }
  ZxValue reply[] = {zx_number(error), zx_number(value)};
  return zx_array(r, reply, error ? 1 : 2);
}
#endif
