#ifndef ZIRAN_PROCESS_STREAM_ENDPOINT_HOST_H
#define ZIRAN_PROCESS_STREAM_ENDPOINT_HOST_H

/* A numeric IPv4 address and port fit exactly in 48 bits. Keep native
 * sockaddr layouts and socket descriptors private to the service. */
static ZxValue stream_endpoint_value(const struct sockaddr_in *peer) {
  return zx_number(ntohl(peer->sin_addr.s_addr) * 65536.0 + ntohs(peer->sin_port));
}

static ZxValue stream_endpoint(ZxRuntime *r, ProcessStreams *streams, int slot,
                               ZxValue req, const char *op) {
  int fd = streams->fd[slot] - 1, result;
  struct sockaddr_in peer = {0};
  socklen_t size = sizeof peer;
  if (!strcmp(op, "shutdown")) {
    int how;
    if (stream_integer(r, req, "how", 0, 2, &how)) {
      return stream_error(r, EINVAL, op);
    }
    result = shutdown(fd, how);
  } else if (streams->family[slot] != 2) {
    return stream_error(r, EAFNOSUPPORT, op);
  } else if (!strcmp(op, "bind")) {
    int port;
    double address = file_number(r, req, "address", -1);
    if (stream_integer(r, req, "port", 0, 65535, &port)) {
      return stream_error(r, EINVAL, op);
    }
    if (!(address >= 0x7f000000 && address <= 0x7fffffff &&
          address == floor(address))) {
      return stream_error(r, EACCES, op);
    }
    peer.sin_family = AF_INET;
    peer.sin_addr.s_addr = htonl((uint32_t)address);
    peer.sin_port = htons((uint16_t)port);
    result = bind(fd, (struct sockaddr *)&peer, size);
  } else if (!strcmp(op, "name")) {
    if (getsockname(fd, (struct sockaddr *)&peer, &size)) {
      return stream_error(r, errno, op);
    }
    return file_reply(r, "value", stream_endpoint_value(&peer));
  } else if (streams->datagram[slot]) {
    return stream_error(r, EOPNOTSUPP, op);
  } else if (!strcmp(op, "listen")) {
    int backlog;
    if (stream_integer(r, req, "backlog", 0, INT_MAX, &backlog)) {
      return stream_error(r, EINVAL, op);
    }
    /* listen on an unbound socket would implicitly bind every interface. */
    if (getsockname(fd, (struct sockaddr *)&peer, &size)) {
      return stream_error(r, errno, op);
    }
    if ((ntohl(peer.sin_addr.s_addr) >> 24) != 127) {
      return stream_error(r, EACCES, op);
    }
    result = listen(fd, backlog);
  } else if (!strcmp(op, "accept")) {
    int next = 0;
    while (next < 64 && streams->fd[next]) {
      ++next;
    }
    if (next == 64) {
      return stream_error(r, EMFILE, op);
    }
    int client = accept4(fd, (struct sockaddr *)&peer, &size, SOCK_CLOEXEC);
    if (client < 0) {
      return stream_error(r, errno, op);
    }
    streams->fd[next] = client + 1;
    streams->family[next] = 2;
    ZxValue values[] = {zx_number(next), stream_endpoint_value(&peer)};
    return file_reply(r, "value", zx_array(r, values, 2));
  } else {
    return stream_error(r, ENOSYS, op);
  }
  return result < 0 ? stream_error(r, errno, op)
                    : file_reply(r, "value", zx_number(result));
}
#endif
