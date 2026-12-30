/* Process affinity is a bitmap of permitted logical CPUs, including holes. */
#include <ziran_value.h>

static double cpu_count(void) {
  zx_value reply = zxv_call3(zxv_native("host.scheduler"), zxv_number(4), zxv_number(0),
                             zxv_number(8192));
  if (zxv_as_number(zxv_get(reply, zxv_number(0)))) {
    zxv_throw(zxv_string("cannot read CPU affinity"));
  }
  zx_value bits = zxv_get(reply, zxv_number(1));
  int count = 0;
  for (int i = 0; i < zxv_length(bits); i++) {
    unsigned word = (unsigned)zxv_char_code(bits, i);
    while (word) {
      word &= word - 1;
      count++;
    }
  }
  return count;
}

static zx_value platform(void) {
  return zxv_call0(zxv_native("process.platform"));
}

static double heap_bytes(void) {
  return zxv_gc_count() * 1024;
}

static void collect(void) {
  zxv_gc_collect();
}

static zx_value retain(zx_value value) {
  return value;
}

static void zx_module_init(void) {
  zxv_export("platform", zxv_callback(platform));
  zxv_export("cpuCount", zxv_callback(cpu_count));
  zxv_export("heapBytes", zxv_callback(heap_bytes));
  zxv_export("collect", zxv_callback(collect));
  zxv_export("retain", zxv_callback(retain));
}
