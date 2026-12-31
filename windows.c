/* Windows invocation facts use the same UTF-16 code units as ZX strings. */
#include "zx/runtime.h"
#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include "platform-host.h"
#include <wchar.h>

static LPWSTR *arguments(int *count) {
  return CommandLineToArgvW(GetCommandLineW(), count);
}

static WCHAR *executable(void) {
  DWORD capacity = 256;
  while (capacity <= 32768) {
    WCHAR *path = malloc(capacity * sizeof *path);
    if (!path) {
      return NULL;
    }
    DWORD n = GetModuleFileNameW(NULL, path, capacity);
    if (n && n < capacity) {
      return path;
    }
    free(path);
    if (!n) {
      break;
    }
    capacity *= 2;
  }
  return NULL;
}

static WCHAR *environment(const WCHAR *name, size_t length) {
  if (!length || length > 32767 || wmemchr(name, 0, length) ||
      wmemchr(name, L'=', length)) {
    return NULL;
  }
  WCHAR *key = calloc(length + 1, sizeof *key);
  if (!key) {
    return NULL;
  }
  wmemcpy(key, name, length);
  DWORD capacity = 128;
  WCHAR *value = NULL;
  while (capacity <= 32768) {
    value = malloc(capacity * sizeof *value);
    if (!value) {
      break;
    }
    SetLastError(ERROR_SUCCESS);
    DWORD n = GetEnvironmentVariableW(key, value, capacity);
    if (!n && GetLastError() == ERROR_SUCCESS) {
      value[0] = 0;
      break;
    }
    if (n && n < capacity) {
      break;
    }
    free(value);
    value = NULL;
    if (!n) {
      break;
    }
    capacity = n;
  }
  free(key);
  return value;
}

static ZxValue method_argv(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)fn;
  (void)args;
  (void)count;
  int argc = 0;
  LPWSTR *words = arguments(&argc);
  if (!words) {
    zx_error("process.argv: cannot parse Windows command line");
  }
  ZxValue result = zx_array(r, NULL, 0);
  for (int i = 0; i < argc; i++) {
    zx_set(r, result, zx_number(i), zx_string(r, words[i], wcslen(words[i])));
  }
  LocalFree(words);
  return result;
}

static ZxValue take_text(ZxRuntime *r, WCHAR *text, int empty_is_null) {
  ZxValue value =
      text && (*text || !empty_is_null) ? zx_string(r, text, wcslen(text)) : zx_null();
  free(text);
  return value;
}

static ZxValue method_exe_path(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                               size_t count) {
  (void)fn;
  (void)args;
  (void)count;
  return take_text(r, executable(), 0);
}

static ZxValue env_value(ZxRuntime *r, const ZxValue *args, size_t count,
                         int empty_is_null) {
  if (!count || args[0].type != ZX_STRING) {
    zx_error("process.env: expected a string");
  }
  return take_text(r, environment(args[0].heap->text, args[0].heap->length),
                   empty_is_null);
}

static ZxValue method_env(ZxRuntime *r, ZxValue fn, const ZxValue *args, size_t count) {
  (void)fn;
  return env_value(r, args, count, 0);
}

static ZxValue method_env_value(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  (void)fn;
  return env_value(r, args, count, 1);
}

void zx_process_register(ZxRuntime *r) {
  zx_register_native(r, "process.platform", process_platform);
  zx_register_native(r, "process.heapBytes", process_heap_bytes);
  zx_register_native(r, "process.argv", method_argv);
  zx_register_native(r, "process.exePath", method_exe_path);
  zx_register_native(r, "process.env", method_env);
  zx_register_native(r, "process.envValue", method_env_value);
}
