// Process bindings for Tao: argv, environment, executable path and
// child spawn/poll for Linux and Android hosts.

#include "zx/runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char *self_executable(void) {
  static char path[4096];
  ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
  if (length <= 0) {
    return NULL;
  }
  path[length] = 0;
  return path;
}

static ZxValue method_argv(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)fn;
  (void)args;
  (void)count;
  FILE *file = fopen("/proc/self/cmdline", "rb");
  if (!file) {
    return zx_array(r, NULL, 0);
  }
  /* /proc/self/cmdline separates words with NUL bytes; split on them. */
  ZxValue items[512];
  size_t used = 0;
  char word[4096];
  size_t length = 0;
  for (;;) {
    int ch = fgetc(file);
    int done = ch == EOF;
    if (ch == EOF || ch == 0) {
      word[length] = 0;
      if (length > 0 && used < 512) {
        items[used++] = zx_utf8(r, word);
      }
      length = 0;
      if (done) {
        break;
      }
      continue;
    }
    if (length + 1 < sizeof word) {
      word[length++] = (char)ch;
    }
  }
  fclose(file);
  return zx_array(r, items, used);
}

static ZxValue method_exe_path(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                               size_t count) {
  (void)fn;
  (void)args;
  (void)count;
  const char *path = self_executable();
  return path ? zx_utf8(r, path) : zx_null();
}

static ZxValue environment_value(ZxRuntime *r, const ZxValue *args, size_t count,
                                 int empty_is_null) {
  char *name = zx_check_string(r, args, count, 0, NULL, "env");
  const char *value = getenv(name);
  free(name);
  return value && (*value || !empty_is_null) ? zx_utf8(r, value) : zx_null();
}

static ZxValue method_env(ZxRuntime *r, ZxValue fn, const ZxValue *args, size_t count) {
  (void)fn;
  return environment_value(r, args, count, 0);
}

static ZxValue method_env_value(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  (void)fn;
  return environment_value(r, args, count, 1);
}

static ZxValue method_spawn(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "spawn");
  if (count < 2 || (args[1].type != ZX_ARRAY && args[1].type != ZX_VOID &&
                    args[1].type != ZX_NULL)) {
    free(path);
    zx_error("spawn needs an argument array");
  }
  const char *argv[256] = {path};
  size_t used = 1;
  if (args[1].type == ZX_ARRAY) {
    uint32_t length = args[1].heap->length;
    if (length > 254) {
      length = 254;
    }
    for (uint32_t i = 0; i < length; i++) {
      size_t bytes;
      char *word = zx_to_utf8_bytes(r, args[1].heap->items[i], &bytes);
      argv[used++] = word;
    }
  }
  pid_t child = fork();
  if (child == 0) {
    execvp(path, (char *const *)argv);
    _exit(127);
  }
  for (size_t i = 1; i < used; i++) {
    free((void *)argv[i]);
  }
  free(path);
  if (child < 0) {
    return zx_number(-1);
  }
  return zx_number((double)child);
}

static ZxValue method_poll(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)r;
  (void)fn;
  int pid = (int)zx_check_number(args, count, 0, "poll");
  if (pid <= 0) {
    return zx_number(-2);
  }
  int status = 0;
  pid_t done = waitpid(pid, &status, WNOHANG);
  if (done == 0) {
    return zx_number(-1); /* still running */
  }
  if (done < 0) {
    return zx_number(errno == ECHILD ? -2 : -3);
  }
  if (WIFEXITED(status)) {
    return zx_number(WEXITSTATUS(status));
  }
  if (WIFSIGNALED(status)) {
    return zx_number(128 + WTERMSIG(status));
  }
  return zx_number(-3);
}

static ZxValue method_wait(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)r;
  (void)fn;
  int pid = (int)zx_check_number(args, count, 0, "wait");
  if (pid <= 0) {
    return zx_number(-2);
  }
  int status = 0;
  pid_t done = waitpid(pid, &status, 0);
  if (done < 0) {
    return zx_number(errno == ECHILD ? -2 : -3);
  }
  if (WIFEXITED(status)) {
    return zx_number(WEXITSTATUS(status));
  }
  if (WIFSIGNALED(status)) {
    return zx_number(128 + WTERMSIG(status));
  }
  return zx_number(-3);
}

static ZxValue method_access(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "access");
  int result = access(path, F_OK);
  free(path);
  return zx_number(result);
}

static ZxValue method_mkdir(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "mkdir");
  int result = mkdir(path, 0777);
  free(path);
  return zx_number(result);
}

static ZxValue method_unlink(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "unlink");
  int result = unlink(path);
  free(path);
  return zx_number(result);
}

static ZxValue method_rename(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)fn;
  char *from = zx_check_string(r, args, count, 0, NULL, "rename");
  char *to = zx_check_string(r, args, count, 1, NULL, "rename");
  int result = rename(from, to);
  free(from);
  free(to);
  return zx_number(result);
}

/* Keep the status bindings available for callers of the raw natives. */
static ZxValue method_access_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  return zx_boolean(method_access(r, fn, args, count).number == 0);
}

static ZxValue method_mkdir_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                               size_t count) {
  return zx_boolean(method_mkdir(r, fn, args, count).number == 0);
}

static ZxValue method_unlink_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  return zx_boolean(method_unlink(r, fn, args, count).number == 0);
}

static ZxValue method_rename_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  return zx_boolean(method_rename(r, fn, args, count).number == 0);
}

static ZxValue method_exit(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)r;
  (void)fn;
  int status = (int)zx_check_number(args, count, 0, "exit");
  exit(status);
}

void zx_process_register(ZxRuntime *r, void *host) {
  (void)host;
  zx_register_native(r, "process.argv", method_argv);
  zx_register_native(r, "process.exePath", method_exe_path);
  zx_register_native(r, "process.env", method_env);
  zx_register_native(r, "process.envValue", method_env_value);
  zx_register_native(r, "process.spawn", method_spawn);
  zx_register_native(r, "process.poll", method_poll);
  zx_register_native(r, "process.wait", method_wait);
  zx_register_native(r, "process.exit", method_exit);
  zx_register_native(r, "process.access", method_access);
  zx_register_native(r, "process.accessOk", method_access_ok);
  zx_register_native(r, "process.mkdir", method_mkdir);
  zx_register_native(r, "process.mkdirOk", method_mkdir_ok);
  zx_register_native(r, "process.unlink", method_unlink);
  zx_register_native(r, "process.unlinkOk", method_unlink_ok);
  zx_register_native(r, "process.rename", method_rename);
  zx_register_native(r, "process.renameOk", method_rename_ok);
}
