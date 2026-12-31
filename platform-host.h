#ifndef ZIRAN_PROCESS_PLATFORM_HOST_H
#define ZIRAN_PROCESS_PLATFORM_HOST_H
#include "zx/runtime.h"
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

EM_JS(double, process_page_heap_bytes, (void), {
  const memory = globalThis.performance && globalThis.performance.memory;
  return memory ? memory.usedJSHeapSize : -1;
});
#endif

/* A page keeps application values in JavaScript. The native bridge's empty
   program owns only the values crossing into providers. */
static ZxValue process_heap_bytes(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                  size_t count) {
  (void)self;
  (void)args;
  (void)count;
#ifdef __EMSCRIPTEN__
  if (!r->program.module_count) {
    double bytes = process_page_heap_bytes();
    if (bytes < 0) {
      zx_error("No heap measurements available in this browser");
    }
    return zx_number(bytes);
  }
#endif
  /* Same accounting as ZX_BUILTIN_GC_COUNT, in bytes instead of KiB. */
  return zx_number((double)r->heap_count * sizeof(ZxHeap) +
                   (double)r->allocation_bytes);
}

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
