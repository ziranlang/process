#ifndef ZIRAN_PROCESS_SANDBOX_HOST_H
#define ZIRAN_PROCESS_SANDBOX_HOST_H

#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <sys/prctl.h>

/* Rules and O_PATH references belong to one service. A closed handle must
 * never start naming another file, even when Linux reuses the descriptor. */
typedef struct {
  int handle, fd, ruleset;
} SandboxFile;

typedef struct {
  SandboxFile files[64];
  unsigned serial;
} ProcessSandbox;

static SandboxFile *sandbox_lookup(ProcessSandbox *sandbox, double handle) {
  for (size_t i = 0; i < sizeof sandbox->files / sizeof *sandbox->files; i++) {
    if (sandbox->files[i].handle == handle) {
      return &sandbox->files[i];
    }
  }
  return NULL;
}

static int sandbox_private_fd(ProcessSandbox *sandbox, double fd) {
  for (size_t i = 0; i < sizeof sandbox->files / sizeof *sandbox->files; i++) {
    SandboxFile *file = &sandbox->files[i];
    if (file->handle && file->fd == fd) {
      return 1;
    }
  }
  return 0;
}

static void sandbox_dispose(ProcessSandbox *sandbox) {
  for (size_t i = 0; i < sizeof sandbox->files / sizeof *sandbox->files; i++) {
    if (sandbox->files[i].handle) {
      close(sandbox->files[i].fd);
    }
  }
}

static int sandbox_filter(ZxRuntime *r, ZxValue data) {
  size_t size = 0;
  int kind = 0;
  const void *bytes = zx_byte_view(r, data);
  if (bytes) {
    size = data.heap->length;
  } else {
    bytes = zx_numeric_elements(data, &kind, &size);
    if (kind != ZX_TA_U8) {
      bytes = NULL;
    }
  }
  if (!bytes || !size || size % sizeof(struct sock_filter) ||
      size > BPF_MAXINSNS * sizeof(struct sock_filter)) {
    errno = EINVAL;
    return -1;
  }
  /* The kernel copies and verifies the classic BPF instructions synchronously. */
  struct sock_fprog program = {.len = size / sizeof(struct sock_filter),
                               .filter = (struct sock_filter *)bytes};
  return syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &program);
}

static int sandbox_apply(ZxRuntime *r, ProcessSandbox *sandbox, ZxValue request,
                         const char *op) {
  if (!strcmp(op, "no-new-privs")) {
    return prctl(PR_SET_NO_NEW_PRIVS, 1UL, 0UL, 0UL, 0UL);
  }
  if (!strcmp(op, "unshare")) {
    return unshare(CLONE_NEWUSER | CLONE_NEWNET);
  }
  if (!strcmp(op, "filter")) {
    return sandbox_filter(r, zx_get(r, request, file_key(r, "data")));
  }
  int create = !strcmp(op, "create");
  double access = file_number(r, request, "access", 0);
  if ((create || !strcmp(op, "add")) &&
      !(access >= 1 && access <= 0x1fff && access == floor(access))) {
    errno = EINVAL;
    return -1;
  }
  if (create || !strcmp(op, "path")) {
    SandboxFile *slot = sandbox_lookup(sandbox, 0);
    if (!slot || sandbox->serial >= 0x1fffffff) {
      errno = EMFILE;
      return -1;
    }
    int fd;
    if (create) {
      struct landlock_ruleset_attr rules = {.handled_access_fs = (uint64_t)access};
      fd = syscall(SYS_landlock_create_ruleset, &rules, sizeof rules.handled_access_fs,
                   0);
    } else {
      char *path = file_text(r, request, "path");
      if (!path) {
        errno = EINVAL;
        return -1;
      }
      /* Reject procfs magic links to inherited descriptors. */
      struct open_how how = {.flags = O_PATH | O_CLOEXEC,
                             .resolve = RESOLVE_NO_MAGICLINKS};
      fd = syscall(SYS_openat2, AT_FDCWD, path, &how, sizeof how);
      int error = errno;
      free(path);
      errno = error;
    }
    if (fd < 0) {
      return -1;
    }
    *slot = (SandboxFile){0x20000000 + (int)++sandbox->serial, fd, create};
    return slot->handle;
  }
  SandboxFile *file = sandbox_lookup(sandbox, file_number(r, request, "handle", -1));
  if (!file || !file->handle) {
    errno = EBADF;
    return -1;
  }
  if (!strcmp(op, "close")) {
    file->handle = 0;
    return close(file->fd);
  }
  if (!file->ruleset) {
    errno = EBADF;
    return -1;
  }
  if (!strcmp(op, "restrict")) {
    return syscall(SYS_landlock_restrict_self, file->fd, 0);
  }
  if (!strcmp(op, "add")) {
    SandboxFile *parent =
        sandbox_lookup(sandbox, file_number(r, request, "parent", -1));
    if (!parent || !parent->handle || parent->ruleset) {
      errno = EBADF;
      return -1;
    }
    struct landlock_path_beneath_attr rule = {.allowed_access = (uint64_t)access,
                                              .parent_fd = parent->fd};
    return syscall(SYS_landlock_add_rule, file->fd, LANDLOCK_RULE_PATH_BENEATH, &rule,
                   0);
  }
  errno = EINVAL;
  return -1;
}
#endif
