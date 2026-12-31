#ifndef ZIRAN_PROCESS_PAIR_HOST_H
#define ZIRAN_PROCESS_PAIR_HOST_H

/* Private Linux socket pairs. Only data crosses this interface. In particular
 * no caller-supplied control buffer or raw descriptor reaches the kernel. */
static ZxValue pair_open(ZxRuntime *r, ProcessStreams *streams, ZxValue req) {
  int type, nonblock, handles[2], fds[2];
  if (stream_integer(r, req, "type", 1, 5, &type) ||
      (type != SOCK_STREAM && type != SOCK_SEQPACKET) ||
      stream_integer(r, req, "nonblock", 0, 1, &nonblock)) {
    return stream_error(r, EINVAL, "socketpair");
  }
  int count = 0;
  for (int i = 0; i < 64 && count < 2; ++i) {
    if (!streams->fd[i]) handles[count++] = i;
  }
  if (count < 2) return stream_error(r, EMFILE, "socketpair");
  if (socketpair(AF_UNIX, type | SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0), 0, fds)) {
    return stream_error(r, errno, "socketpair");
  }
  for (int i = 0; i < 2; ++i) {
    streams->fd[handles[i]] = fds[i] + 1;
    streams->paired[handles[i]] = 1;
  }
  ZxValue result[] = {zx_number(handles[0]), zx_number(handles[1])};
  return file_reply(r, "value", zx_array(r, result, 2));
}

/* The attachment has already been resolved from the service-owned table.
 * Incoming rights are discarded by Linux (no control buffer). Voyager closes
 * keymap descriptors without reading them, so none need to enter the guest. */
static ZxValue stream_message(ZxRuntime *r, int fd, ZxValue req, const char *op, int attached) {
  int flags, length;
  if (stream_integer(r, req, "flags", 0, MSG_DONTWAIT, &flags) ||
      (flags && flags != MSG_DONTWAIT)) return stream_error(r, EINVAL, op);
  struct iovec vec = {0};
  struct msghdr msg = {.msg_iov = &vec, .msg_iovlen = 1};
  if (!strcmp(op, "sendmsg")) {
    ZxValue data = zx_get(r, req, file_key(r, "data"));
    if (data.type != ZX_STRING || !zx_byte_view(r, data) || data.heap->length > 131072)
      return stream_error(r, EINVAL, op);
    vec.iov_base = (void *)zx_byte_view(r, data);
    vec.iov_len = data.heap->length;
    union { struct cmsghdr align; unsigned char bytes[CMSG_SPACE(sizeof(int))]; } control = {0};
    if (attached >= 0) {
      if (!vec.iov_len) return stream_error(r, EINVAL, op);
      msg.msg_control = control.bytes;
      msg.msg_controllen = sizeof control.bytes;
      struct cmsghdr *header = CMSG_FIRSTHDR(&msg);
      header->cmsg_level = SOL_SOCKET;
      header->cmsg_type = SCM_RIGHTS;
      header->cmsg_len = CMSG_LEN(sizeof(int));
      memcpy(CMSG_DATA(header), &attached, sizeof attached);
    }
    ssize_t n = sendmsg(fd, &msg, flags | MSG_NOSIGNAL);
    return n < 0 ? stream_error(r, errno, op) : file_reply(r, "value", zx_number(n));
  }
  if (stream_integer(r, req, "length", 0, 131072, &length))
    return stream_error(r, EINVAL, op);
  char *buf = malloc((size_t)length + 1);
  if (!buf) return stream_error(r, ENOMEM, op);
  vec.iov_base = buf + 1;
  vec.iov_len = (size_t)length;
  ssize_t n = recvmsg(fd, &msg, flags);
  int error = errno;
  buf[0] = (char)(msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC));
  ZxValue result = n < 0 ? stream_error(r, error, op)
                         : file_reply(r, "value", zx_byte_string(r, buf, (size_t)n + 1));
  free(buf);
  return result;
}
#endif
