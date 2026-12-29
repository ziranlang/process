#ifndef ZIRAN_PROCESS_CHILD_SIGNAL_H
#define ZIRAN_PROCESS_CHILD_SIGNAL_H
#include "child-wait.h"
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <sys/syscall.h>

#if defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
/* An unreaped direct child pins its identity. Validate the kernel's parent
 * relationship on the same handle used for delivery without consuming status. */
static int signal_child_handle(pid_t pid) {
  int fd = (int)syscall(SYS_pidfd_open, pid, 0);
  if (fd >= 0) {
    siginfo_t info = {0};
    if (waitid(P_PIDFD, fd, &info, WEXITED | WNOHANG | WNOWAIT)) {
      int error = errno;
      close(fd);
      errno = error == ECHILD ? ESRCH : error;
      return -1;
    }
  }
  return fd;
}

static int signal_handle(int fd, int number, unsigned flags) {
  return syscall(SYS_pidfd_send_signal, fd, number, NULL, flags) ? errno : 0;
}

/* In a shared session unrelated processes can join a new group. A numeric
 * group broadcast would signal them too. Walk only children of confirmed
 * members, pin each with a pidfd, and deliver to the verified set. */
typedef struct SignalMember {
  pid_t pid;
  int fd;
  struct SignalMember *next;
} SignalMember;

static int signal_add_member(SignalMember **members, pid_t pid, int fd) {
  SignalMember *member = malloc(sizeof *member);
  if (!member) {
    close(fd);
    return ENOMEM;
  }
  *member = (SignalMember){pid, fd, *members};
  *members = member;
  return 0;
}

static int signal_descendants(SignalMember **members, SignalMember *parent,
                              pid_t group) {
  char path[128];
  snprintf(path, sizeof path, "/proc/%d/task", parent->pid);
  DIR *tasks = opendir(path);
  if (!tasks) {
    return errno == ENOENT ? 0 : errno;
  }
  int error = 0;
  struct dirent *task;
  while (!error) {
    errno = 0;
    task = readdir(tasks);
    if (!task) {
      error = errno;
      break;
    }
    if (task->d_name[0] == '.') {
      continue;
    }
    snprintf(path, sizeof path, "/proc/%d/task/%.10s/children", parent->pid,
             task->d_name);
    FILE *children = fopen(path, "re");
    if (!children) {
      error = errno == ENOENT ? 0 : errno;
      continue;
    }
    int pid;
    while (!error && fscanf(children, "%d", &pid) == 1) {
      if (pid <= 1 || getpgid(pid) != group) {
        continue;
      }
      int fd = (int)syscall(SYS_pidfd_open, pid, 0);
      if (fd < 0) {
        error = errno == ESRCH ? 0 : errno;
        continue;
      }
      /* PID reuse between reading children and opening the handle must
       * not grant authority over a replacement process. */
      snprintf(path, sizeof path, "/proc/%d/status", pid);
      FILE *status = fopen(path, "re");
      int ppid = 0;
      if (status) {
        char line[256];
        while (fgets(line, sizeof line, status) &&
               sscanf(line, "PPid: %d", &ppid) != 1) {
        }
        if (ferror(status)) {
          error = EIO;
        }
        fclose(status);
      } else if (errno != ENOENT) {
        error = errno;
      }
      if (error || ppid != parent->pid || signal_handle(parent->fd, 0, 0) ||
          signal_handle(fd, 0, 0)) {
        close(fd);
        continue;
      }
      error = signal_add_member(members, pid, fd);
    }
    if (!error && ferror(children)) {
      error = EIO;
    }
    fclose(children);
  }
  closedir(tasks);
  return error;
}

static int signal_shared_group(ProcessChildren *children, pid_t group, int number) {
  SignalMember *members = NULL, *pending = NULL;
  int error = 0;
  for (ProcessChild *p = children->head; p && !error; p = p->next) {
    if (getpgid(p->pid) == group) {
      int fd = signal_child_handle(p->pid);
      error = fd < 0 ? errno : signal_add_member(&pending, p->pid, fd);
    }
  }
  while (pending) {
    SignalMember *p = pending;
    pending = p->next;
    p->next = members;
    members = p;
    if (!error && number) {
      error = signal_descendants(&pending, p, group);
    }
  }
  int delivered = 0, failure = ESRCH;
  while (members) {
    SignalMember *p = members;
    members = p->next;
    if (!error && getpgid(p->pid) == group) {
      int code = signal_handle(p->fd, number, 0);
      if (!code) {
        delivered = 1;
      } else if (code != ESRCH) {
        failure = code;
      }
    }
    close(p->fd);
    free(p);
  }
  return error ? error : delivered ? 0 : failure;
}
#endif

static int process_signal(ProcessChildren *children, int target, int number) {
  if (target == 0 || target == -1 || target == INT_MIN || number < 0 || number > 64) {
    return EINVAL;
  }
  pid_t pid = target < 0 ? -target : target;
  ProcessChild *entry = process_owned(children, pid);
  if (!entry) {
    return ESRCH;
  }
  if (target < 0 &&
      (entry->group == PROCESS_INHERITED || pid == getpgrp() || getpgid(pid) != pid)) {
    return EPERM;
  }
#if defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
  int fd = signal_child_handle(pid);
  if (fd < 0) {
    return errno;
  }
  int error;
  if (target > 0) {
    error = signal_handle(fd, number, 0);
  } else if (entry->group == PROCESS_NEW_SESSION) {
    /* A foreign process cannot enter this child's session. The kernel's
     * group operation also reaches orphans after the leader exits. */
    const unsigned process_group = 1U << 2; /* PIDFD_SIGNAL_PROCESS_GROUP */
    error = getsid(pid) == pid ? signal_handle(fd, number, process_group) : EPERM;
  } else {
    error = signal_shared_group(children, pid, number);
  }
  close(fd);
  return error;
#else
  return ENOSYS;
#endif
}
#endif
