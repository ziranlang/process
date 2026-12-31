#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include "arguments.h"
#include "file-host.h"
#include "home-host.h"
#include "hostname-host.h"
#if defined(__linux__) && !defined(__ANDROID__)
#include "child-host.h"
#include "unix-stream-host.h"
#ifdef __x86_64__
#include "sandbox-host.h"
#endif

typedef struct {
  ProcessChildren *children;
  ProcessStreams streams;
#ifdef __x86_64__
  ProcessSandbox sandbox;
#endif
} ProcessCommand;

static void process_command_close(void *data) {
  ProcessCommand *command = data;
#ifdef __x86_64__
  sandbox_dispose(&command->sandbox);
#endif
  process_streams_close(&command->streams);
  process_children_close(command->children);
  free(command);
}
#endif
#include "services.h"
#include <math.h>
#include <string.h>

extern char **environ;

/* Every variable as given to this process, including empty values. */
static ZxValue process_environment(ZxRuntime *r) {
  ZxValue result = zx_object(r, NULL, NULL, 0);
  for (char **entry = environ; entry && *entry; entry++) {
    const char *equals = strchr(*entry, '=');
    if (equals && equals != *entry) {
      zx_set(r, result, zx_utf8_bytes(r, *entry, (size_t)(equals - *entry)),
             zx_utf8(r, equals + 1));
    }
  }
  return result;
}

static ZxValue process_executable(ZxRuntime *r) {
  size_t capacity = 4096;
  for (;;) {
    char *path = malloc(capacity);
    if (!path) {
      return zx_null();
    }
    ssize_t length = readlink("/proc/self/exe", path, capacity);
    if (length < 0 || (size_t)length < capacity || capacity > SIZE_MAX / 2) {
      ZxValue result = length < 0 || (size_t)length >= capacity
                           ? zx_null()
                           : zx_utf8_bytes(r, path, (size_t)length);
      free(path);
      return result;
    }
    free(path);
    capacity *= 2;
  }
}

static ZxValue process_fact(ZxRuntime *r, const char *name) {
  if (strcmp(name, "environment") == 0) {
    return process_environment(r);
  }
  if (strcmp(name, "execPath") == 0) {
    return process_executable(r);
  }
  if (strcmp(name, "pid") == 0) {
    return zx_number((double)getpid());
  }
  if (strcmp(name, "cwd") == 0) {
    char *path = getcwd(NULL, 0);
    ZxValue result = path ? zx_utf8(r, path) : zx_null();
    free(path);
    return result;
  }
  if (strcmp(name, "hostname") == 0) {
    struct utsname info;
    const char *hostname = zx_process_hostname(&info);
    return hostname ? zx_utf8(r, hostname) : zx_null();
  }
  if (strcmp(name, "homedir") == 0) {
    const char *home = getenv("HOME");
    if (home) {
      return zx_utf8(r, home);
    }
    char *storage;
    home = zx_process_account_home(geteuid(), &storage);
    ZxValue result = home ? zx_utf8(r, home) : zx_null();
    free(storage);
    return result;
  }
  return zx_null();
}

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
    ZxValue child = zx_get(r, request, zx_utf8(r, "child"));
    if (child.type == ZX_STRING) {
      size_t length;
      char *operation = zx_to_utf8_bytes(r, child, &length);
#if defined(__linux__) && !defined(__ANDROID__)
      ZxValue result = child_request(r, ((ProcessCommand *)state)->children, request,
                                     strlen(operation) == length ? operation : "");
#else
      ZxValue error = zx_number(ENOSYS);
      ZxValue result = zx_array(r, &error, 1);
#endif
      free(operation);
      return result;
    }
    ZxValue file = zx_get(r, request, zx_utf8(r, "file"));
    if (file.type == ZX_STRING) {
      char *operation = file_text(r, request, "file");
      if (!operation) {
        return file_error(r, EINVAL, "file", NULL, NULL);
      }
#if defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
      ProcessSandbox *sandbox = &((ProcessCommand *)state)->sandbox;
      if (!strncmp(operation, "sandbox:", 8)) {
        int value = sandbox_apply(r, sandbox, request, operation + 8);
        ZxValue result = value < 0 ? file_error(r, errno, operation, NULL, NULL)
                                   : file_reply(r, "value", zx_number(value));
        free(operation);
        return result;
      }
      if (sandbox->serial &&
          (!strncmp(operation, "fd:", 3) || !strcmp(operation, "beneath")) &&
          sandbox_private_fd(sandbox, file_number(r, request, "fd", -1))) {
        ZxValue result = file_error(r, EBADF, operation, NULL, NULL);
        free(operation);
        return result;
      }
#endif
#if defined(__linux__) && !defined(__ANDROID__)
      if (!strncmp(operation, "fd:", 3)) {
        ProcessCommand *command = state;
        ZxValue result =
            stream_memory_io(r, &command->streams.memory, request, operation + 3);
        free(operation);
        return result;
      }
      if (!strncmp(operation, "stream:", 7)) {
        ProcessCommand *command = state;
        ZxValue result = stream_request(r, &command->streams, request, operation + 7);
        free(operation);
        return result;
      }
#endif
      ZxValue result = process_file(r, request, operation);
      free(operation);
      return result;
    }
    /* The runner returns this status once the program's work has finished. */
    ZxValue pending = zx_get(r, request, zx_utf8(r, "exitCode"));
    if (pending.type == ZX_NUMBER && pending.number >= 0 && pending.number <= 255 &&
        floor(pending.number) == pending.number) {
      r->exit_status = (int)pending.number;
      return zx_void();
    }
    ZxValue status = zx_get(r, request, zx_utf8(r, "status"));
    if (status.type == ZX_NUMBER && status.number >= 0 && status.number <= 255 &&
        floor(status.number) == status.number) {
      zx_exit((int)status.number);
    }
  }
  zx_error("invalid command request");
}

void zx_process_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
#if defined(__linux__) && !defined(__ANDROID__)
  ProcessCommand *command = calloc(1, sizeof *command);
  if (!command || !(command->children = calloc(1, sizeof *command->children))) {
    free(command);
    zx_error("cannot allocate process state");
  }
  zx_register_value_service(r, "process", command_call, command, process_command_close);
#else
  zx_register_value_service(r, "process", command_call, NULL, NULL);
#endif
}
