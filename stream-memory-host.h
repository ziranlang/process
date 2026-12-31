#ifndef ZIRAN_PROCESS_STREAM_MEMORY_HOST_H
#define ZIRAN_PROCESS_STREAM_MEMORY_HOST_H

#include "stream-map-host.h"

/* Only files allocated by this service instance can be attached to a stream.
 * Handles never identify an OS descriptor and are not recycled on close. */
enum { STREAM_MEMORY_BASE = 1073741824 };
typedef struct StreamMemory {
  int id, fd;
  struct StreamMemory *next;
} StreamMemory;

static void stream_memory_close(StreamMemory *file) {
  while (file) {
    StreamMemory *next = file->next;
    close(file->fd);
    free(file);
    file = next;
  }
}

static ZxValue stream_memory_open(ZxRuntime *r, StreamMemory **head, unsigned *serial,
                                  ZxValue req) {
  char *name = file_text(r, req, "name");
  double flags = file_number(r, req, "flags", -1);
  if (!name || !(flags >= 0 && flags <= 3 && flags == floor(flags))) {
    free(name);
    return file_error(r, EINVAL, "memfd_create", NULL, NULL);
  }
  if (*serial > INT_MAX - STREAM_MEMORY_BASE) {
    free(name);
    return file_error(r, EMFILE, "memfd_create", NULL, NULL);
  }
  int fd = process_memfd(name, (unsigned)flags);
  int error = errno;
  free(name);
  if (fd < 0) return file_error(r, error, "memfd_create", NULL, NULL);
  StreamMemory *file = malloc(sizeof *file);
  if (!file) {
    close(fd);
    return file_error(r, ENOMEM, "memfd_create", NULL, NULL);
  }
  file->id = STREAM_MEMORY_BASE + (*serial)++;
  file->fd = fd;
  file->next = *head;
  *head = file;
  return file_reply(r, "value", zx_number(file->id));
}

static ZxValue stream_memory_io(ZxRuntime *r, StreamMemory **head, ZxValue req,
                                const char *op) {
  double id = file_number(r, req, "fd", -1);
  for (StreamMemory **link = head; *link; link = &(*link)->next) {
    StreamMemory *file = *link;
    if (id == file->fd) return file_error(r, EBADF, op, NULL, NULL);
    if (id != file->id) continue;
    int fd = file->fd;
    if (!strcmp(op, "map")) {
      return stream_map(r, fd);
    }
    if (!strcmp(op, "seals")) {
      return stream_seals(r, fd, req);
    }
    if (!strcmp(op, "close")) {
      *link = file->next;
      free(file);
    }
    return file_descriptor_io(r, req, op, fd);
  }
  if (id >= STREAM_MEMORY_BASE || !strcmp(op, "map") || !strcmp(op, "seals")) {
    return file_error(r, EBADF, op, NULL, NULL);
  }
  return file_descriptor(r, req, op);
}
#endif
