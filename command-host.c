#include "arguments.h"
#include "services.h"
#include <math.h>
#include <pwd.h>
#include <string.h>
#include <sys/utsname.h>

static ZxValue process_fact(ZxRuntime *r, const char *name) {
  if (strcmp(name, "cwd") == 0) {
    char *path = getcwd(NULL, 0);
    ZxValue result = path ? zx_utf8(r, path) : zx_null();
    free(path);
    return result;
  }
  if (strcmp(name, "hostname") == 0) {
    struct utsname info;
    return uname(&info) == 0 ? zx_utf8(r, info.nodename) : zx_null();
  }
  if (strcmp(name, "homedir") == 0) {
    const char *home = getenv("HOME");
    if (home) {
      return zx_utf8(r, home);
    }
    struct passwd entry, *record = NULL;
    size_t capacity = 4096;
    for (;;) {
      char *buffer = malloc(capacity);
      if (!buffer) {
        return zx_null();
      }
      int error = getpwuid_r(geteuid(), &entry, buffer, capacity, &record);
      ZxValue result = error == 0 && record && record->pw_dir
                           ? zx_utf8(r, record->pw_dir)
                           : zx_null();
      free(buffer);
      if (error != ERANGE || capacity > SIZE_MAX / 2) {
        return result;
      }
      capacity *= 2;
    }
  }
  return zx_null();
}

/* Only invocation facts and the command result cross this boundary. */
static ZxValue command_call(ZxRuntime *r, void *state, ZxValue request) {
  (void)state;
  if (request.type == ZX_NULL) {
    return process_arguments(r);
  }
  if (request.type == ZX_STRING) {
    char *name = zx_to_utf8(r, request);
    const char *value = getenv(name);
    free(name);
    return value ? zx_utf8(r, value) : zx_null();
  }
  if (request.type == ZX_OBJECT) {
    ZxValue fact = zx_get(r, request, zx_utf8(r, "fact"));
    if (fact.type == ZX_STRING) {
      char *name = zx_to_utf8(r, fact);
      ZxValue result = process_fact(r, name);
      free(name);
      return result;
    }
    ZxValue status = zx_get(r, request, zx_utf8(r, "status"));
    if (status.type == ZX_NUMBER && status.number >= 0 && status.number <= 255 &&
        floor(status.number) == status.number) {
      exit((int)status.number);
    }
  }
  zx_error("invalid command request");
}

void zx_process_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_value_service(r, "process", command_call, NULL, NULL);
}
