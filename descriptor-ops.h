#ifndef ZIRAN_PROCESS_DESCRIPTOR_OPS_H
#define ZIRAN_PROCESS_DESCRIPTOR_OPS_H
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#if defined(SYS_openat2)
#include <linux/openat2.h>
#endif
#endif

/* The kernel checks the entire walk, including symbolic link expansion and
 * concurrent renames. Never check a resolved path and then reopen it. */
static int process_open_beneath(int fd, const char *name) {
#if defined(SYS_openat2)
  struct open_how how = {.flags = O_RDONLY | O_CLOEXEC,
                         .resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS};
  return (int)syscall(SYS_openat2, fd, name, &how, sizeof how);
#else
  (void)fd;
  (void)name;
  errno = ENOSYS;
  return -1;
#endif
}

static int process_pipe(int ends[2]) {
#if defined(SYS_pipe2)
  return (int)syscall(SYS_pipe2, ends, O_CLOEXEC);
#else
  (void)ends;
  errno = ENOSYS;
  return -1;
#endif
}
#endif
