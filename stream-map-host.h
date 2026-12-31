#ifndef ZIRAN_PROCESS_STREAM_MAP_HOST_H
#define ZIRAN_PROCESS_STREAM_MAP_HOST_H

#include <sys/mman.h>

/* Only called after resolving an owned stream memory ID. The mapping has
 * its own lifetime, independent of both the fd and the process service. */
typedef struct {
  unsigned char *bytes;
  size_t size;
} StreamMapping;

static int stream_unmap(StreamMapping *map) {
  if (map->size && munmap(map->bytes, map->size)) {
    return -errno;
  }
  map->size = 0;
  map->bytes = NULL;
  return 0;
}

static void stream_mapping_free(void *data) {
  stream_unmap(data);
  free(data);
}

static const ZxClass stream_mapping_class = {.name = "process.streamMapping",
                                             .finalize = stream_mapping_free};

static ZxValue stream_access(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  StreamMapping *map = zx_userdata_data(fn.heap->items[0], &stream_mapping_class);
  if (!count) {
    return zx_number(stream_unmap(map));
  }
  if (!map->size) {
    return zx_number(-EBADF);
  }
  if ((count != 2 && count != 3) || args[0].type != ZX_NUMBER ||
      args[1].type != ZX_NUMBER) {
    return zx_number(-EINVAL);
  }
  double offset = args[0].number, width = args[1].number;
  if (!(width >= 1 && width <= 4 && width == floor(width) && offset >= 0 &&
        offset <= map->size - width && offset == floor(offset))) {
    return zx_number(-EINVAL);
  }
  unsigned char *p = map->bytes + (size_t)offset;
  uint32_t value = 0;
  if (count == 3) {
    if (args[2].type != ZX_NUMBER ||
        !(args[2].number >= INT32_MIN && args[2].number <= UINT32_MAX &&
          args[2].number == floor(args[2].number))) {
      return zx_number(-EINVAL);
    }
    value = (uint32_t)(int64_t)args[2].number;
    for (unsigned i = 0; i < (unsigned)width; i++) {
      p[i] = (unsigned char)(value >> (8 * i));
    }
    return zx_number(0);
  }
  for (unsigned i = 0; i < (unsigned)width; i++) {
    value |= (uint32_t)p[i] << (8 * i);
  }
  return zx_number(value);
}

static ZxValue stream_map(ZxRuntime *r, int fd) {
  /* Seals are monotonic. Check before fstat so a concurrent resize cannot
   * invalidate the length and turn a later bounded access into SIGBUS. */
  int seals = fcntl(fd, F_GET_SEALS);
  if (seals < 0) {
    return file_error(r, errno, "map", NULL, NULL);
  }
  const int required = F_SEAL_SHRINK | F_SEAL_GROW;
  if ((seals & required) != required) {
    return file_error(r, EPERM, "map", NULL, NULL);
  }
  struct stat st;
  if (fstat(fd, &st)) {
    return file_error(r, errno, "map", NULL, NULL);
  }
  if (st.st_size <= 0 || st.st_size > 64 * 1024 * 1024) {
    return file_error(r, EINVAL, "map", NULL, NULL);
  }
  StreamMapping *map = calloc(1, sizeof *map);
  if (!map) {
    return file_error(r, ENOMEM, "map", NULL, NULL);
  }
  ZxValue owner = zx_userdata(r, &stream_mapping_class, map, zx_void());
  void *bytes = mmap(NULL, st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (bytes == MAP_FAILED) {
    return file_error(r, errno, "map", NULL, NULL);
  }
  map->bytes = bytes;
  map->size = st.st_size;
  return file_reply(r, "value", zx_native_closure(r, stream_access, &owner, 1));
}

static ZxValue stream_seals(ZxRuntime *r, int fd, ZxValue req) {
  double add = file_number(r, req, "add", -2);
  if (!(add >= -1 && add <= 7 && add == floor(add))) {
    return file_error(r, EINVAL, "seals", NULL, NULL);
  }
  int result = add == -1 ? fcntl(fd, F_GET_SEALS) : fcntl(fd, F_ADD_SEALS, (int)add);
  return result < 0 ? file_error(r, errno, "seals", NULL, NULL)
                    : file_reply(r, "value", zx_number(result));
}
#endif
