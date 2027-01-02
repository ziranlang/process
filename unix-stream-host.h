#ifndef ZIRAN_PROCESS_UNIX_STREAM_HOST_H
#define ZIRAN_PROCESS_UNIX_STREAM_HOST_H
#include <poll.h>
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "tcp-stream-host.h"
#include "stream-memory-host.h"

/* Stream indices are scoped to one process service. Neither a poll entry nor
 * an I/O request can name an inherited descriptor or a regular file. */
typedef struct {
  StreamMemory *memory;
  unsigned serial;
  int fd[64], family[64], paired[64],
      datagram[64]; /* fd + 1 so zero-initialized entries are unused. */
} ProcessStreams;

static void process_streams_close(ProcessStreams *streams) {
  stream_memory_close(streams->memory);
  for (unsigned i = 0; i < 64; i++) {
    if (streams->fd[i]) {
      close(streams->fd[i] - 1);
    }
  }
}

static int stream_integer(ZxRuntime *r, ZxValue request, const char *key, int min,
                          int max, int *out) {
  double n = file_number(r, request, key, NAN);
  if (!(n >= min && n <= max && n == floor(n))) {
    return EINVAL;
  }
  *out = (int)n;
  return 0;
}

static ZxValue stream_error(ZxRuntime *r, int error, const char *op) {
  return file_error(r, error, op, NULL, NULL);
}

static ZxValue stream_poll_request(ZxRuntime *r, ProcessStreams *streams, ZxValue req) {
  struct pollfd items[64];
  unsigned char result[128];
  int timeout;
  ZxValue input = zx_get(r, req, file_key(r, "data"));
  if (stream_integer(r, req, "timeout", INT_MIN, INT_MAX, &timeout) ||
      input.type != ZX_STRING || !zx_byte_view(r, input) || input.heap->length > 256 ||
      input.heap->length % 4) {
    return stream_error(r, EINVAL, "poll");
  }
  size_t count = input.heap->length / 4;
  const unsigned char *data = (const unsigned char *)zx_byte_view(r, input);
  for (size_t i = 0; i < count; i++, data += 4) {
    unsigned h = data[0] | (data[1] << 8);
    if (h && (h > 64 || !streams->fd[h - 1])) {
      return stream_error(r, EBADF, "poll");
    }
    items[i].fd = h ? streams->fd[h - 1] - 1 : -1;
    items[i].events = (short)(data[2] | (data[3] << 8));
  }
  if (poll(items, count, timeout) < 0) {
    return stream_error(r, errno, "poll");
  }
  for (size_t i = 0; i < count; ++i) {
    result[2 * i] = (unsigned char)items[i].revents;
    result[2 * i + 1] = (unsigned char)((unsigned short)items[i].revents >> 8);
  }
  return file_reply(r, "value", zx_byte_string(r, (const char *)result, 2 * count));
}

#include "pair-host.h"
#include "stream-endpoint-host.h"

static ZxValue stream_request(ZxRuntime *r, ProcessStreams *streams, ZxValue req,
                              const char *op) {
  int slot;
  if (!strcmp(op, "memory"))
    return stream_memory_open(r, &streams->memory, &streams->serial, req);
  if (!strcmp(op, "pair")) return pair_open(r, streams, req);
  int udp = !strcmp(op, "udp:open");
  if (udp || !strcmp(op, "open")) {
    int family, nonblock;
    if (stream_integer(r, req, "family", udp ? 2 : 1, 2, &family) ||
        stream_integer(r, req, "nonblock", 0, 1, &nonblock)) {
      return stream_error(r, EINVAL, op);
    }
    for (slot = 0; slot < 64 && streams->fd[slot]; ++slot) {
    }
    if (slot == 64) {
      return stream_error(r, EMFILE, op);
    }
    int flags = (udp ? SOCK_DGRAM : SOCK_STREAM) | SOCK_CLOEXEC |
                (nonblock ? SOCK_NONBLOCK : 0);
    int fd = socket(family == 1 ? AF_UNIX : AF_INET, flags, 0);
    if (fd < 0) {
      return stream_error(r, errno, op);
    }
    streams->fd[slot] = fd + 1;
    streams->family[slot] = family;
    streams->datagram[slot] = udp;
    return file_reply(r, "value", zx_number(slot));
  }
  if (!strcmp(op, "poll")) {
    return stream_poll_request(r, streams, req);
  }
  if (stream_integer(r, req, "handle", 0, 63, &slot) || !streams->fd[slot]) {
    return stream_error(r, EBADF, op);
  }
  int fd = streams->fd[slot] - 1;
  if (!strncmp(op, "endpoint:", 9)) return stream_endpoint(r, streams, slot, req, op + 9);
  if (!strcmp(op, "sendmsg") || !strcmp(op, "recvmsg")) {
    if (!streams->paired[slot] && streams->family[slot] != 1)
      return stream_error(r, ENOTSOCK, op);
    int attached = -1;
    ZxValue memory = zx_get(r, req, file_key(r, "memory"));
    if (memory.type != ZX_VOID) {
      if (streams->paired[slot] || strcmp(op, "sendmsg") || memory.type != ZX_NUMBER)
        return stream_error(r, EINVAL, op);
      for (StreamMemory *file = streams->memory; file; file = file->next) {
        if (memory.number == file->id) { attached = file->fd; break; }
      }
      if (attached < 0) return stream_error(r, EBADF, op);
    }
    return stream_message(r, fd, req, op, attached);
  }
  if (streams->family[slot] == 2 && (!strcmp(op, "inet:getfl") || !strcmp(op, "inet:setfl"))) {
    return tcp_stream_request(r, fd, req, op + 5);
  }
  if (!streams->datagram[slot] && !strncmp(op, "tcp:", 4) &&
      streams->family[slot] == 2) {
    return tcp_stream_request(r, fd, req, op + 4);
  }
  if (!strcmp(op, "close")) {
    streams->fd[slot] = 0;
    streams->family[slot] = 0;
    streams->paired[slot] = 0;
    streams->datagram[slot] = 0;
    if (close(fd)) {
      return stream_error(r, errno, op);
    }
    return file_reply(r, "value", zx_number(0));
  }
  if (!strcmp(op, "read")) {
    int count;
    if (stream_integer(r, req, "length", 0, 65536, &count)) {
      return stream_error(r, EINVAL, op);
    }
    char *buf = malloc(count ? (size_t)count : 1);
    if (!buf) {
      return stream_error(r, ENOMEM, op);
    }
    ssize_t n = recv(fd, buf, (size_t)count, 0);
    int error = errno;
    ZxValue result = n < 0 ? stream_error(r, error, op)
                           : file_reply(r, "value", zx_byte_string(r, buf, (size_t)n));
    free(buf);
    return result;
  }
  ZxValue data = zx_get(r, req, file_key(r, "data"));
  if (streams->datagram[slot]) {
    struct sockaddr_in peer;
    if (strcmp(op, "udp:sendto")) {
      return stream_error(r, EOPNOTSUPP, op);
    }
    if (!ipv4_peer(r, req, &peer) || data.type != ZX_STRING || !zx_byte_view(r, data)) {
      return stream_error(r, EINVAL, op);
    }
    if (data.heap->length > 65507) {
      return stream_error(r, EMSGSIZE, op);
    }
    ssize_t n = sendto(fd, zx_byte_view(r, data), data.heap->length, 0,
                       (struct sockaddr *)&peer, sizeof peer);
    return n < 0 ? stream_error(r, errno, op) : file_reply(r, "value", zx_number(n));
  }
  if (!strcmp(op, "write")) {
    if (data.type != ZX_STRING || !zx_byte_view(r, data) || data.heap->length > 65536) {
      return stream_error(r, EINVAL, op);
    }
    ssize_t n = send(fd, zx_byte_view(r, data), data.heap->length, MSG_NOSIGNAL);
    return n < 0 ? stream_error(r, errno, op) : file_reply(r, "value", zx_number(n));
  }
  if (!strcmp(op, "connect") && streams->family[slot] == 1) {
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if (data.type != ZX_STRING || !zx_byte_view(r, data) || !data.heap->length ||
        data.heap->length > sizeof addr.sun_path) {
      return stream_error(r, EINVAL, op);
    }
    memcpy(addr.sun_path, zx_byte_view(r, data), data.heap->length);
    socklen_t len = offsetof(struct sockaddr_un, sun_path) + data.heap->length;
    if (connect(fd, (struct sockaddr *)&addr, len)) {
      return stream_error(r, errno, op);
    }
    return file_reply(r, "value", zx_number(0));
  }
  return stream_error(r, EOPNOTSUPP, op);
}
#endif
