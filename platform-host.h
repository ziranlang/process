#ifndef ZIRAN_PROCESS_PLATFORM_HOST_H
#define ZIRAN_PROCESS_PLATFORM_HOST_H
#include "zx/runtime.h"
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

/* Resolve this on the executing host. A portable image can move across OSes. */
static ZxValue process_platform(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                size_t count) {
  (void)self;
  (void)args;
  (void)count;
#if defined(__EMSCRIPTEN__)
  return zx_utf8(r, "web");
#elif defined(__ANDROID__)
  return zx_utf8(r, "android");
#elif defined(_WIN32)
  return zx_utf8(r, "win32");
#elif defined(__APPLE__) && TARGET_OS_IPHONE
  return zx_utf8(r, "ios");
#elif defined(__APPLE__)
  return zx_utf8(r, "darwin");
#elif defined(__linux__)
  return zx_utf8(r, "linux");
#else
  return zx_utf8(r, "unknown");
#endif
}
#endif
