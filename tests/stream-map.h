#include <math.h>

static ZxValue memory_request(ZxRuntime *r, const char *op, int fd, double arg,
                              int error) {
  ZxValue keys[] = {zx_utf8(r, "file"),  zx_utf8(r, "fd"),     zx_utf8(r, "name"),
                    zx_utf8(r, "flags"), zx_utf8(r, "length"), zx_utf8(r, "add")};
  ZxValue args[] = {zx_utf8(r, op), zx_number(fd),  zx_utf8(r, "process-map-check"),
                    zx_number(2),   zx_number(arg), zx_number(arg)};
  ZxValue result =
      r->call_value_service(r, zx_utf8(r, "process"), zx_object(r, keys, args, 6));
  ZxValue failure = zx_get(r, result, zx_utf8(r, "error"));
  if (error) {
    ZxValue number = zx_get(r, failure, zx_utf8(r, "errno"));
    assert(number.type == ZX_NUMBER && number.number == -error);
  } else {
    assert(failure.type == ZX_VOID);
  }
  return zx_get(r, result, zx_utf8(r, "value"));
}

static int mapping_count(void) {
  FILE *maps = fopen("/proc/self/maps", "r");
  assert(maps);
  int count = 0;
  char line[512];
  while (fgets(line, sizeof line, maps)) {
    if (strstr(line, "/memfd:process-map-check")) {
      count++;
    }
  }
  assert(!ferror(maps) && !fclose(maps));
  return count;
}

static double mapped_call(ZxRuntime *r, ZxValue map, size_t count, double offset,
                          double width, double value) {
  ZxValue args[] = {zx_number(offset), zx_number(width), zx_number(value)};
  ZxValue result = zx_call(r, map, args, count);
  assert(result.type == ZX_NUMBER);
  return result.number;
}

static void check_stream_map(void) {
  ZxRuntime runtime = {0}, *r = &runtime;
  zx_process_prepare(r, NULL);
  int baseline = fd_count();
  FILE *regular = tmpfile();
  assert(regular);
  int raw = fileno(regular);
  assert(raw >= 0);
  memory_request(r, "fd:map", raw, 0, EBADF);
  memory_request(r, "fd:seals", raw, -1, EBADF);
  assert(!fclose(regular));
  for (int i = 0; i < 2; i++) {
    int bad = memory_request(r, "stream:memory", 0, 0, 0).number;
    memory_request(r, "fd:ftruncate", bad, i ? 67108865 : 0, 0);
    memory_request(r, "fd:seals", bad, 6, 0);
    memory_request(r, "fd:map", bad, 0, EINVAL);
    memory_request(r, "fd:close", bad, 0, 0);
  }
  int id = memory_request(r, "stream:memory", 0, 0, 0).number;
  memory_request(r, "fd:ftruncate", id, 8, 0);
  memory_request(r, "fd:map", id, 0, EPERM);
  memory_request(r, "fd:seals", id, 8, EINVAL);
  memory_request(r, "fd:seals", id, 1.5, EINVAL);
  assert(memory_request(r, "fd:seals", id, 2, 0).number == 0);
  memory_request(r, "fd:map", id, 0, EPERM);
  memory_request(r, "fd:seals", id, 5, 0);
  assert(memory_request(r, "fd:seals", id, -1, 0).number == 7);
  memory_request(r, "fd:ftruncate", id, 4, EPERM);
  memory_request(r, "fd:ftruncate", id, 9, EPERM);
  ZxValue map = memory_request(r, "fd:map", id, 0, 0);
  memory_request(r, "fd:map", id, 0, 0);
  memory_request(r, "fd:close", id, 0, 0);
  memory_request(r, "fd:map", id, 0, EBADF);
  assert(fd_count() == baseline && mapping_count() == 2);
  assert(mapped_call(r, map, 3, 1, 4, 0xff123456) == 0);
  assert(mapped_call(r, map, 2, 1, 4, 0) == 0xff123456);
  assert(mapped_call(r, map, 2, 1, 1, 0) == 0x56);
  assert(mapped_call(r, map, 2, 2, 2, 0) == 0x1234);
  assert(mapped_call(r, map, 2, 2, 3, 0) == 0xff1234);
  assert(mapped_call(r, map, 3, 5, 4, 0) == -EINVAL);
  assert(mapped_call(r, map, 2, -1, 1, 0) == -EINVAL);
  assert(mapped_call(r, map, 2, 0, 5, 0) == -EINVAL);
  assert(mapped_call(r, map, 2, 0, 0, 0) == -EINVAL);
  assert(mapped_call(r, map, 2, 0.5, 1, 0) == -EINVAL);
  assert(mapped_call(r, map, 3, 0, 1, NAN) == -EINVAL);
  pid_t pid = fork();
  assert(pid >= 0);
  if (!pid) {
    assert(mapped_call(r, map, 2, 1, 4, 0) == 0xff123456);
    assert(!mapped_call(r, map, 3, 4, 4, 0x89abcdef));
    _exit(0);
  }
  int status;
  assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status));
  assert(mapped_call(r, map, 2, 4, 4, 0) == 0x89abcdef);
  assert(!mapped_call(r, map, 0, 0, 0, 0));
  assert(mapped_call(r, map, 2, 0, 1, 0) == -EBADF);
  assert(mapping_count() == 1);
  zx_dispose(r);
  assert(mapping_count() == 0 && fd_count() == baseline);
  puts("PASS sealed shared memory, fork visibility, bounds and mapping release");
}
