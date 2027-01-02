#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
/* Run in a private empty working directory. */
#include "../file-host.h"
#include <assert.h>
#if defined(__linux__) && !defined(__ANDROID__)
#include "../unix-stream-host.h"

static ZxValue endpoint_call(ZxRuntime *r, ProcessStreams *streams, ZxValue req,
                             const char *op, int error) {
  ZxValue reply = stream_request(r, streams, req, op);
  ZxValue problem = zx_get(r, reply, file_key(r, "error"));
  if (error) {
    assert(problem.type == ZX_OBJECT);
    assert(zx_get(r, problem, file_key(r, "errno")).number == -error);
  } else {
    assert(problem.type == ZX_VOID);
  }
  return zx_get(r, reply, file_key(r, "value"));
}

static void check_endpoints(ZxRuntime *r) {
  ProcessStreams streams = {0};
  ZxValue req = zx_object(r, NULL, NULL, 0);
  zx_set(r, req, file_key(r, "family"), zx_number(2));
  zx_set(r, req, file_key(r, "nonblock"), zx_number(1));
  zx_set(r, req, file_key(r, "backlog"), zx_number(2));
  zx_set(r, req, file_key(r, "port"), zx_number(0));
  for (int udp = 0; udp <= 1; ++udp) {
    ZxValue id = endpoint_call(r, &streams, req, udp ? "udp:open" : "open", 0);
    zx_set(r, req, file_key(r, "handle"), id);
    endpoint_call(r, &streams, req, "endpoint:listen", udp ? EOPNOTSUPP : EACCES);
    zx_set(r, req, file_key(r, "address"), zx_number(0));
    endpoint_call(r, &streams, req, "endpoint:bind", EACCES);
    zx_set(r, req, file_key(r, "address"), zx_number(INADDR_LOOPBACK));
    endpoint_call(r, &streams, req, "endpoint:bind", 0);
    ZxValue name = endpoint_call(r, &streams, req, "endpoint:name", 0);
    assert(name.type == ZX_NUMBER && (uint64_t)name.number >> 16 == INADDR_LOOPBACK);
    uint16_t port = (uint16_t)(uint64_t)name.number;
    assert(port);
    if (udp) continue;
    endpoint_call(r, &streams, req, "endpoint:listen", 0);
    endpoint_call(r, &streams, req, "endpoint:accept", EAGAIN);
    int client = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port),
                               .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    assert(!connect(client, (struct sockaddr *)&addr, sizeof addr));
    ZxValue accepted = endpoint_call(r, &streams, req, "endpoint:accept", 0);
    ZxValue handle = zx_get(r, accepted, zx_number(0));
    assert(handle.type == ZX_NUMBER && handle.number == 1);
    assert(fcntl(streams.fd[1] - 1, F_GETFD) == FD_CLOEXEC);
    zx_set(r, req, file_key(r, "handle"), handle);
    zx_set(r, req, file_key(r, "how"), zx_number(1));
    endpoint_call(r, &streams, req, "endpoint:shutdown", 0);
    char byte;
    assert(read(client, &byte, 1) == 0);
    close(client);
  }
  process_streams_close(&streams);
}

static void check_stream_memory(ZxRuntime *r) {
  ProcessStreams streams = {0};
  ZxValue req = zx_object(r, NULL, NULL, 0);
  zx_set(r, req, file_key(r, "name"), file_key(r, "frame"));
  zx_set(r, req, file_key(r, "flags"), zx_number(0));
  zx_set(r, req, file_key(r, "family"), zx_number(1));
  zx_set(r, req, file_key(r, "nonblock"), zx_number(0));
  ZxValue reply = stream_request(r, &streams, req, "open");
  zx_set(r, req, file_key(r, "handle"), zx_get(r, reply, file_key(r, "value")));
  reply = stream_request(r, &streams, req, "memory");
  ZxValue id = zx_get(r, reply, file_key(r, "value"));
  assert(id.type == ZX_NUMBER && id.number >= STREAM_MEMORY_BASE);
  int raw = streams.memory->fd;
  zx_set(r, req, file_key(r, "fd"), zx_number(raw));
  reply = stream_memory_io(r, &streams.memory, req, "close");
  assert(zx_get(r, reply, file_key(r, "error")).type == ZX_OBJECT);
  assert(fcntl(raw, F_GETFD) == FD_CLOEXEC);
  zx_set(r, req, file_key(r, "fd"), id);
  stream_memory_io(r, &streams.memory, req, "close");
  assert(!streams.memory && fcntl(raw, F_GETFD) == -1 && errno == EBADF);
  stream_request(r, &streams, req, "memory");
  assert(streams.memory && streams.memory->id != id.number);
  double invalid[] = {0, 1, streams.memory->fd, id.number, id.number + 0.5};
  for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
    zx_set(r, req, file_key(r, "memory"), zx_number(invalid[i]));
    reply = stream_request(r, &streams, req, "sendmsg");
    ZxValue error = zx_get(r, reply, file_key(r, "error"));
    assert(error.type == ZX_OBJECT && zx_get(r, error, file_key(r, "errno")).number == -EBADF);
  }
  raw = streams.memory->fd;
  process_streams_close(&streams);
  assert(fcntl(raw, F_GETFD) == -1 && errno == EBADF);
}
#endif

static ZxValue call(ZxRuntime *r, ZxValue request, const char *op, int error) {
  ZxValue reply = process_file(r, request, op);
  ZxValue problem = zx_get(r, reply, file_key(r, "error"));
  if (error) {
    assert(problem.type == ZX_OBJECT);
    assert(zx_get(r, problem, file_key(r, "errno")).number == -error);
  } else {
    assert(problem.type == ZX_VOID);
  }
  return zx_get(r, reply, file_key(r, "value"));
}

int main(void) {
  ZxRuntime runtime = {0};
  ZxRuntime *r = &runtime;
  {
    int file = open("snapshot", O_CREAT | O_RDWR | O_EXCL, 0600);
    assert(file >= 0 && write(file, "a\0\xff", 3) == 3);
    ZxValue req = zx_object(r, NULL, NULL, 0);
    zx_set(r, req, file_key(r, "position"), zx_number(1));
    zx_set(r, req, file_key(r, "length"), zx_number(65536));
    ZxValue reply = file_descriptor_io(r, req, "readBytes", file);
    ZxValue bytes = zx_get(r, reply, file_key(r, "value"));
    assert(bytes.type == ZX_STRING && bytes.heap->length == 2);
    assert(!memcmp(zx_byte_view(r, bytes), "\0\xff", 2) && lseek(file, 0, SEEK_CUR) == 3);
    zx_set(r, req, file_key(r, "length"), zx_number(65537));
    reply = file_descriptor_io(r, req, "readBytes", file);
    assert(zx_get(r, reply, file_key(r, "error")).type == ZX_OBJECT);
    close(file);
    assert(!unlink("snapshot"));
  }
  ZxValue request = zx_object(r, NULL, NULL, 0);
  zx_set(r, request, file_key(r, "path"), file_key(r, "body.zx"));
  call(r, request, "realpath", ENOENT);
  zx_set(r, request, file_key(r, "flags"), file_key(r, "wx"));
  char input[65537];
  for (size_t i = 0; i < sizeof input; i++) {
    input[i] = (char)i;
  }
  zx_set(r, request, file_key(r, "data"), zx_byte_string(r, input, sizeof input));
  call(r, request, "write", 0);
  call(r, request, "write", EEXIST);
  assert(!symlink("body.zx", "alias"));
  zx_set(r, request, file_key(r, "path"), file_key(r, "alias"));
  char *actual = zx_to_utf8(r, call(r, request, "realpath", 0));
  char *expected = realpath("body.zx", NULL);
  assert(expected && !strcmp(actual, expected));
  free(actual);
  free(expected);
  int kind = 0;
  size_t length = 0;
  ZxValue view = call(r, request, "read", 0);
  const void *data = zx_numeric_elements(view, &kind, &length);
  assert(kind == ZX_TA_U8 && length == sizeof input && !memcmp(data, input, length));
  zx_set(r, request, file_key(r, "byteString"), zx_boolean(1));
  ZxValue raw = call(r, request, "read", 0);
  assert(raw.type == ZX_STRING && raw.heap->length == sizeof input);
  assert(!memcmp(zx_byte_view(r, raw), input, sizeof input));
  zx_set(r, request, file_key(r, "regular"), zx_boolean(1));
  call(r, request, "read", ELOOP);
  zx_set(r, request, file_key(r, "path"), file_key(r, "."));
  call(r, request, "read", EINVAL);
  zx_set(r, request, file_key(r, "path"), file_key(r, "alias"));
  assert(!unlink("alias") && !unlink("body.zx"));
  zx_set(r, request, file_key(r, "data"), zx_byte_string(r, "", 0));
  call(r, request, "write", 0);
  raw = call(r, request, "read", 0);
  assert(zx_byte_view(r, raw) && !raw.heap->length);
  assert(!unlink("alias"));
  /* A second open description grows the file before the first writer asks
     for its position. Its answer must remain independent of the file size. */
  int first = open("append", O_RDWR | O_CREAT | O_EXCL | O_APPEND, 0600);
  int second = open("append", O_WRONLY | O_APPEND);
  assert(first >= 0 && second >= 0 && !unlink("append"));
  assert(write(first, "ab", 2) == 2 && write(second, "cd", 2) == 2);
  request = zx_object(r, NULL, NULL, 0);
  zx_set(r, request, file_key(r, "fd"), zx_number(first));
  assert(call(r, request, "fd:tell", 0).number == 2);
  call(r, request, "fd:ftruncate", EINVAL);
  zx_set(r, request, file_key(r, "length"), zx_number(1.5));
  call(r, request, "fd:ftruncate", EINVAL);
  zx_set(r, request, file_key(r, "length"), zx_number(9007199254740992.0));
  call(r, request, "fd:ftruncate", EOVERFLOW);
  assert(lseek(second, 0, SEEK_END) == 4);
  zx_set(r, request, file_key(r, "length"), zx_number(1));
  call(r, request, "fd:ftruncate", 0);
  assert(call(r, request, "fd:tell", 0).number == 2);
  assert(lseek(second, 0, SEEK_END) == 1);
  assert(!close(first) && !close(second));
  call(r, request, "fd:ftruncate", EBADF);
#if defined(SYS_memfd_create)
  request = zx_object(r, NULL, NULL, 0);
  call(r, request, "memfd_create", EINVAL);
  zx_set(r, request, file_key(r, "name"), file_key(r, "private-buffer"));
  zx_set(r, request, file_key(r, "flags"), zx_number(4));
  call(r, request, "memfd_create", EINVAL);
  zx_set(r, request, file_key(r, "flags"), zx_number(0));
  int memory = (int)call(r, request, "memfd_create", 0).number;
  assert(memory >= 0 && (fcntl(memory, F_GETFD) & FD_CLOEXEC));
  zx_set(r, request, file_key(r, "fd"), zx_number(memory));
  zx_set(r, request, file_key(r, "length"), zx_number(4096));
  call(r, request, "fd:ftruncate", 0);
  assert(lseek(memory, 0, SEEK_END) == 4096);
  call(r, request, "fd:close", 0);
#endif
#if defined(__linux__) && !defined(__ANDROID__)
  zx_set(r, request, file_key(r, "command"), zx_number(1));
  int ordinary = open("/dev/null", O_RDWR | O_CLOEXEC);
  assert(ordinary >= 0);
  zx_set(r, request, file_key(r, "fd"), zx_number(ordinary));
  call(r, request, "fd:pcm", ENOTTY);
  zx_set(r, request, file_key(r, "command"), zx_number(8));
  call(r, request, "fd:pcm", ENOTTY);
  zx_set(r, request, file_key(r, "command"), zx_number(9));
  call(r, request, "fd:pcm", EINVAL);
  close(ordinary);
  check_stream_memory(r);
  check_endpoints(r);
#endif
  zx_dispose(r);
  return 0;
}
