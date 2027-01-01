#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../io-internal.h"
#include "../child-signal.h"
#include <assert.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

void zx_process_prepare(ZxRuntime *, void *);

static int service_fork(ZxRuntime *r, int error) {
  ZxValue key = zx_utf8(r, "child"), op = zx_utf8(r, "fork");
  ZxValue request = zx_object(r, &key, &op, 1);
  ZxValue result = r->call_value_service(r, zx_utf8(r, "process"), request);
  assert(result.type == ZX_ARRAY && result.heap->length == 2);
  assert(result.heap->items[0].number == error);
  return (int)result.heap->items[1].number;
}

static void *hold_thread(void *data) {
  char byte;
  assert(read(*(int *)data, &byte, 1) == 0);
  return NULL;
}

static void check_fork_rejection(ZxRuntime *r) {
  struct sigaction ignore = {.sa_handler = SIG_IGN}, saved;
  assert(!sigaction(SIGCHLD, &ignore, &saved));
  assert(service_fork(r, ENOTSUP) == 0);
  assert(!sigaction(SIGCHLD, &saved, NULL));
  int ends[2];
  pthread_t thread;
  assert(!pipe(ends));
  assert(!pthread_create(&thread, NULL, hold_thread, ends));
  assert(service_fork(r, ENOTSUP) == 0);
  close(ends[1]);
  assert(!pthread_join(thread, NULL));
  close(ends[0]);
}

static void check_owned_wait(void) {
  ProcessChildren *owner = calloc(1, sizeof *owner), other = {0};
  ProcessChild *entry = malloc(sizeof *entry);
  assert(owner && entry);
  pid_t pid = fork();
  assert(pid >= 0);
  if (!pid) {
    raise(SIGSTOP);
    for (;;) {
      pause();
    }
  }
  process_track(owner, entry, pid);
  int status;
  assert(process_wait(&other, pid, &status, WUNTRACED) == -1 && errno == ECHILD);
  assert(process_wait(&other, -1, &status, WNOHANG) == -1 && errno == ECHILD);
  assert(process_wait(owner, 0, &status, WUNTRACED) == pid && WIFSTOPPED(status));
  assert(process_wait(owner, -1, &status, WNOHANG) == 0);
  assert(process_signal(&other, pid, SIGKILL) == ESRCH);
  assert(process_signal(owner, -pid, 0) == EPERM);
  assert(process_signal(owner, pid, SIGCONT) == 0);
  assert(process_wait(owner, -getpgrp(), &status, WCONTINUED) == pid &&
         WIFCONTINUED(status));
  assert(process_signal(owner, pid, SIGKILL) == 0);
  struct rusage usage = {0};
  assert(process_wait_usage(&other, pid, &status, 0, &usage) == -1 && errno == ECHILD);
  assert(process_wait_usage(owner, -1, &status, 0, &usage) == pid &&
         WTERMSIG(status) == SIGKILL);
  assert(usage.ru_nvcsw > 0);
  assert(process_wait(owner, pid, &status, 0) == -1 && errno == ECHILD);
  assert(process_signal(owner, pid, 0) == ESRCH);
  process_children_close(owner);
}

static void check_owned_group(int session) {
  ProcessChildren owner = {0}, other = {0};
  ProcessChild *entry = malloc(sizeof *entry);
  int ready[2], status;
  assert(entry && !pipe(ready));
  pid_t leader = fork();
  assert(leader >= 0);
  if (!leader) {
    alarm(5);
    assert(session ? setsid() > 0 : !setpgid(0, 0));
    pid_t worker = fork();
    assert(worker >= 0);
    if (worker) {
      assert(write(ready[1], &worker, sizeof worker) == sizeof worker);
      if (session) {
        _exit(17);
      }
    }
    alarm(5);
    for (;;) {
      pause();
    }
  }
  close(ready[1]);
  pid_t worker, foreign = -1;
  assert(read(ready[0], &worker, sizeof worker) == sizeof worker);
  close(ready[0]);
  process_track(&owner, entry, leader);
  entry->group = session ? PROCESS_NEW_SESSION : PROCESS_NEW_GROUP;
  if (session) {
    siginfo_t info = {0};
    assert(!waitid(P_PID, leader, &info, WEXITED | WNOWAIT));
  } else {
    foreign = fork();
    assert(foreign >= 0);
    if (!foreign) {
      alarm(5);
      for (;;) {
        pause();
      }
    }
    assert(!setpgid(foreign, leader));
  }
  assert(process_signal(&other, -leader, SIGKILL) == ESRCH);
  assert(!process_signal(&owner, -leader, SIGKILL));
  assert(process_wait(&owner, leader, &status, 0) == leader);
  assert(session ? WIFEXITED(status) && WEXITSTATUS(status) == 17
                 : WTERMSIG(status) == SIGKILL);
  assert(process_signal(&owner, -leader, 0) == ESRCH);
  assert(waitpid(worker, &status, 0) == worker && WTERMSIG(status) == SIGKILL);
  if (!session) {
    assert(waitpid(foreign, &status, WNOHANG) == 0);
    assert(!kill(foreign, SIGKILL));
    assert(waitpid(foreign, &status, 0) == foreign);
  }
}

static const char *change_path;

static void interrupted(int number) {
  (void)number;
}

static int change_kind;

static void change_after_read(void) {
  if (change_kind) {
    int change = change_kind;
    change_kind = 0;
    if (change == 1) {
      assert(truncate(change_path, 0) == 0);
    } else {
      int out = open(change_path, O_WRONLY | O_APPEND);
      assert(out >= 0 && write(out, "X", 1) == 1);
      close(out);
    }
  }
}

static ssize_t changing_read(int fd, void *bytes, size_t length) {
  ssize_t result = read(fd, bytes, length);
  change_after_read();
  return result;
}

static ssize_t changing_pread(int fd, void *bytes, size_t length, off_t offset) {
  ssize_t result = pread(fd, bytes, length, offset);
  change_after_read();
  return result;
}

#define read changing_read
#define pread changing_pread
#include "../files-host.c"
#include "../folders-host.c"
#include "../console-host.c"
#undef read
#undef pread
#include "../capture-host.c"
void zx_process_register(ZxRuntime *, void *);

static ZxValue invoke(ZxRuntime *r, const char *name, ZxValue *args, size_t count,
                      int success) {
  ZxValue result;
  int ok = zx_protected_call(r, zx_native(r, zx_utf8(r, name)), args, count, &result);
  if (ok != success) {
    char *error = zx_to_utf8(r, result);
    fprintf(stderr, "%s: %s\n", name, error);
    free(error);
  }
  assert(ok == success);
  return result;
}

static ZxValue method(ZxRuntime *r, ZxValue object, const char *name, int success) {
  ZxValue result;
  int ok = zx_protected_call(r, zx_get(r, object, zx_utf8(r, name)), NULL, 0, &result);
  assert(ok == success);
  return result;
}

static ZxValue file_read(ZxRuntime *r, ZxValue file, double offset, double limit,
                         int success) {
  ZxValue args[] = {zx_number(offset), zx_number(limit)}, result;
  int ok = zx_protected_call(r, zx_get(r, file, zx_utf8(r, "read")), args, 2, &result);
  if (ok != success) {
    char *error = zx_to_utf8(r, result);
    fprintf(stderr, "regularFile.read: %s\n", error);
    free(error);
  }
  assert(ok == success);
  return result;
}

static int fd_count(void) {
  DIR *directory = opendir("/proc/self/fd");
  assert(directory);
  int count = 0;
  while (readdir(directory)) {
    count++;
  }
  closedir(directory);
  return count;
}

typedef struct {
  ZxValue mutex;
  pthread_mutex_t state;
  pthread_cond_t ready;
  int started, acquired;
} MutexContender;

static void *mutex_contend(void *data) {
  MutexContender *contender = data;
  ZxRuntime runtime = {0};
  pthread_mutex_lock(&contender->state);
  contender->started = 1;
  pthread_cond_signal(&contender->ready);
  pthread_mutex_unlock(&contender->state);
  ZxValue lease = mutex_acquire(&runtime, zx_void(), &contender->mutex, 1);
  pthread_mutex_lock(&contender->state);
  contender->acquired = 1;
  pthread_mutex_unlock(&contender->state);
  method(&runtime, lease, "close", 1);
  zx_dispose(&runtime);
  return NULL;
}

static int helper(int argc, char **argv) {
  if (argc < 2 || strncmp(argv[1], "--", 2)) {
    return -1;
  }
  if (!strcmp(argv[1], "--echo")) {
    for (int i = 2; i < argc; i++) {
      fwrite(argv[i], 1, strlen(argv[i]) + 1, stdout);
    }
    return 0;
  }
  if (!strcmp(argv[1], "--environment")) {
    const char *value = getenv("ZX_PROCESS_TEST");
    if (!value || strcmp(value, "owned value") || getenv("ZX_PROCESS_REMOVE")) {
      return 12;
    }
    fputs(value, stdout);
    return 0;
  }
  if (!strcmp(argv[1], "--nonzero")) {
    return 7;
  }
  if (!strcmp(argv[1], "--overflow")) {
    for (;;) {
      char bytes[4096] = {0};
      if (write(1, bytes, sizeof bytes) < 0) {
        return 1;
      }
    }
  }
  if (!strcmp(argv[1], "--hang")) {
    for (;;) {
      pause();
    }
  }
  if (!strcmp(argv[1], "--escape-group")) {
    alarm(10);
    assert(setpgid(0, getpgid(getppid())) == 0);
    assert(write(1, "ready", 5) == 5);
    for (;;) {
      pause();
    }
  }
  if (!strcmp(argv[1], "--descendant")) {
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
      for (;;) {
        pause();
      }
    }
    printf("%d", child);
    return 0;
  }
  return 2;
}

#include "stream-map.h"
#include "file-paths.h"
#ifdef __x86_64__
#include "sandbox.h"
#endif

int main(int argc, char **argv) {
  int helper_result = helper(argc, argv);
  if (helper_result >= 0) {
    return helper_result;
  }
  assert(argc == 3);
  const char *root = argv[1];
  ZxRuntime runtime = {0};
  ZxRuntime *r = &runtime;
  zx_process_register(r, NULL);
  zx_process_prepare(r, NULL);
  check_stream_map();
  check_file_paths(r, root);
#ifdef __x86_64__
  check_sandbox(r, root);
#endif
  check_owned_wait();
  pid_t foreign = fork();
  assert(foreign >= 0);
  if (!foreign) {
    _exit(17);
  }
  ZxValue pid_arg = zx_number(foreign);
  assert(invoke(r, "process.poll", &pid_arg, 1, 1).number == -2);
  assert(invoke(r, "process.wait", &pid_arg, 1, 1).number == -2);
  int foreign_status;
  assert(waitpid(foreign, &foreign_status, 0) == foreign &&
         WEXITSTATUS(foreign_status) == 17);
  ZxValue spawn_args[] = {zx_utf8(r, "/bin/false"), zx_null()};
  pid_arg = invoke(r, "process.spawn", spawn_args, 2, 1);
  assert(pid_arg.number > 0);
  assert(invoke(r, "process.wait", &pid_arg, 1, 1).number == 1);
  assert(invoke(r, "process.wait", &pid_arg, 1, 1).number == -2);
  int original_fds = fd_count();
  int pipe_fds[2];
  assert(pipe(pipe_fds) == 0);
  assert(write(pipe_fds[1], "abc", 3) == 3);
  close(pipe_fds[1]);
  ZxValue descriptor_args[] = {zx_number(pipe_fds[0]), zx_number(2)};
  invoke(r, "process.readDescriptor", descriptor_args, 2, 0);
  assert(fcntl(pipe_fds[0], F_GETFD) >= 0);
  close(pipe_fds[0]);
  assert(pipe(pipe_fds) == 0);
  assert(write(pipe_fds[1], "ab", 2) == 2);
  unsigned char untouched[] = {9, 9, 9, 9, 9, 9};
  ZxValue buffer = zx_numeric_array(r, ZX_TA_U8, untouched, sizeof untouched);
  ZxValue into_args[] = {zx_number(pipe_fds[0]), buffer, zx_number(1), zx_number(4)};
  assert(invoke(r, "process.readInto", into_args, 4, 1).number == 2);
  int read_kind;
  size_t read_size;
  const unsigned char *read_bytes = zx_numeric_elements(buffer, &read_kind, &read_size);
  assert(read_size == 6 && read_bytes[0] == 9 && read_bytes[1] == 'a' &&
         read_bytes[2] == 'b' && read_bytes[3] == 9);
  assert(fcntl(pipe_fds[0], F_GETFD) >= 0);
  close(pipe_fds[0]);
  close(pipe_fds[1]);
  for (int partial = 0; partial < 2; partial++) {
    assert(pipe(pipe_fds) == 0);
    struct sigaction action = {0}, previous;
    action.sa_handler = interrupted;
    sigemptyset(&action.sa_mask);
    assert(sigaction(SIGUSR1, &action, &previous) == 0);
    pid_t writer = fork();
    assert(writer >= 0);
    if (!writer) {
      close(pipe_fds[0]);
      usleep(10000);
      kill(getppid(), SIGUSR1);
      usleep(10000);
      assert(write(pipe_fds[1], "abc", 3) == 3);
      close(pipe_fds[1]);
      _exit(0);
    }
    close(pipe_fds[1]);
    descriptor_args[0] = zx_number(pipe_fds[0]);
    descriptor_args[1] = zx_number(3);
    if (partial) {
      into_args[0] = descriptor_args[0];
      assert(invoke(r, "process.readInto", into_args, 4, 1).number == 3);
    } else {
      invoke(r, "process.readDescriptor", descriptor_args, 2, 1);
    }
    close(pipe_fds[0]);
    int writer_status;
    assert(waitpid(writer, &writer_status, 0) == writer &&
           WEXITSTATUS(writer_status) == 0);
    assert(sigaction(SIGUSR1, &previous, NULL) == 0);
  }
  ZxValue mutex = invoke(r, "process.createMutex", NULL, 0, 1);
  ZxValue mutex_lease = method(r, mutex, "acquire", 1);
  MutexContender contention = {.mutex = mutex,
                               .state = PTHREAD_MUTEX_INITIALIZER,
                               .ready = PTHREAD_COND_INITIALIZER};
  pthread_t worker;
  assert(pthread_create(&worker, NULL, mutex_contend, &contention) == 0);
  pthread_mutex_lock(&contention.state);
  while (!contention.started) {
    pthread_cond_wait(&contention.ready, &contention.state);
  }
  pthread_mutex_unlock(&contention.state);
  usleep(20000);
  pthread_mutex_lock(&contention.state);
  assert(!contention.acquired);
  pthread_mutex_unlock(&contention.state);
  method(r, mutex_lease, "close", 1);
  assert(pthread_join(worker, NULL) == 0 && contention.acquired);
  pthread_cond_destroy(&contention.ready);
  pthread_mutex_destroy(&contention.state);
  char path[4352], link[4352];
  snprintf(path, sizeof path, "%s/source", root);
  snprintf(link, sizeof link, "%s/link", root);
  char private_path[4352];
  snprintf(private_path, sizeof private_path, "%s/permissions/nested", root);
  ZxValue directory_args[] = {zx_utf8(r, private_path)};
  mode_t previous_umask = umask(0777);
  invoke(r, "process.privateDirectory", directory_args, 1, 1);
  umask(previous_umask);
  assert(chmod(private_path, 0000) == 0);
  invoke(r, "process.privateDirectory", directory_args, 1, 1);
  struct stat info;
  assert(stat(private_path, &info) == 0 && (info.st_mode & 0777) == 0700);
  assert(symlink(private_path, link) == 0);
  directory_args[0] = zx_utf8(r, link);
  invoke(r, "process.privateDirectory", directory_args, 1, 0);
  assert(stat(private_path, &info) == 0 && (info.st_mode & 0777) == 0700);
  unlink(link);
  int fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
  assert(fd >= 0 && write(fd, "abc", 3) == 3);
  close(fd);
  struct timespec times[] = {{1700000000, 123456789}, {1700000000, 123456789}};
  assert(utimensat(AT_FDCWD, path, times, 0) == 0);
  ZxValue stamp_arg[] = {zx_utf8(r, path)};
  ZxValue stamp_result = invoke(r, "process.snapshot", stamp_arg, 1, 1);
  char *exact_ns = zx_to_utf8(r, zx_get(r, stamp_result, zx_utf8(r, "modified")));
  assert(!strcmp(exact_ns, "1700000000123456789"));
  free(exact_ns);
  ZxValue regular = invoke(r, "process.openRegularFile", stamp_arg, 1, 1);
  int regular_kind;
  size_t regular_length;
  ZxValue part = file_read(r, regular, 1, 2, 1);
  const unsigned char *part_bytes =
      zx_numeric_elements(part, &regular_kind, &regular_length);
  assert(part_bytes && regular_kind == ZX_TA_U8 && regular_length == 2 &&
         !memcmp(part_bytes, "bc", 2));
  assert(file_read(r, regular, 3, 1, 1).type == ZX_USERDATA);
  file_read(r, regular, -1, 1, 0);
  file_read(r, regular, 0, 65537, 0);
  method(r, regular, "snapshot", 1);
  method(r, regular, "close", 1);
  method(r, regular, "close", 1);
  file_read(r, regular, 0, 1, 0);
  method(r, regular, "snapshot", 0);
  for (int i = 0; i < 64; i++) {
    regular = invoke(r, "process.openRegularFile", stamp_arg, 1, 1);
    method(r, regular, "close", 1);
  }
  regular = invoke(r, "process.openRegularFile", stamp_arg, 1, 1);
  change_path = path;
  change_kind = 2;
  file_read(r, regular, 0, 1, 0);
  method(r, regular, "close", 1);
  fd = open(path, O_WRONLY | O_TRUNC);
  assert(fd >= 0 && ftruncate(fd, INT64_C(5368709120)) == 0);
  close(fd);
  regular = invoke(r, "process.openRegularFile", stamp_arg, 1, 1);
  part = file_read(r, regular, 4294967296.0, 1, 1);
  part_bytes = zx_numeric_elements(part, &regular_kind, &regular_length);
  assert(part_bytes && regular_length == 1 && part_bytes[0] == 0);
  method(r, regular, "close", 1);
  fd = open(path, O_WRONLY | O_TRUNC);
  assert(fd >= 0 && write(fd, "abc", 3) == 3);
  close(fd);
  assert(symlink(path, link) == 0);
  ZxValue read_args[] = {zx_utf8(r, link), zx_number(3), zx_boolean(0)};
  invoke(r, "process.openRegularFile", read_args, 1, 0);
  ZxValue followed_args[] = {zx_utf8(r, link), zx_boolean(1)};
  regular = invoke(r, "process.openRegularFile", followed_args, 2, 1);
  method(r, regular, "close", 1);
  invoke(r, "process.readRegular", read_args, 3, 0);
  read_args[2] = zx_boolean(1);
  ZxValue bytes = invoke(r, "process.readRegular", read_args, 3, 1);
  int kind;
  size_t length;
  assert(zx_numeric_elements(bytes, &kind, &length) && length == 3);
  read_args[0] = zx_utf8(r, path);
  change_path = path;
  change_kind = 1;
  invoke(r, "process.readRegular", read_args, 3, 0);
  fd = open(path, O_WRONLY);
  assert(fd >= 0 && write(fd, "abc", 3) == 3);
  close(fd);
  change_kind = 2;
  invoke(r, "process.readRegular", read_args, 3, 0);
  char copy_path[4352];
  snprintf(copy_path, sizeof copy_path, "%s/failed-copy", root);
  ZxValue copy_args[] = {zx_utf8(r, path), zx_utf8(r, copy_path), zx_number(4)};
  change_kind = 1;
  invoke(r, "process.copyExclusive", copy_args, 3, 0);
  assert(access(copy_path, F_OK) != 0);
  read_args[0] = zx_utf8(r, link);
  ZxValue metadata_args[] = {read_args[0]};
  ZxValue metadata = invoke(r, "process.snapshot", metadata_args, 1, 1);
  char *metadata_kind = zx_to_utf8(r, zx_get(r, metadata, zx_utf8(r, "kind")));
  assert(!strcmp(metadata_kind, "symlink"));
  free(metadata_kind);
  unlink(path);
  assert(invoke(r, "process.readRegular", read_args, 3, 1).type == ZX_NULL);
  read_args[2] = zx_boolean(0);
  invoke(r, "process.readRegular", read_args, 3, 0);
  unlink(link);
  assert(mkfifo(path, 0600) == 0);
  read_args[0] = zx_utf8(r, path);
  invoke(r, "process.readRegular", read_args, 3, 0);
  invoke(r, "process.openRegularFile", read_args, 1, 0);
  unlink(path);
  snprintf(path, sizeof path, "%s/lease", root);
  ZxValue lock_args[] = {zx_utf8(r, path)};
  ZxValue lease = invoke(r, "process.tryFileLock", lock_args, 1, 1);
  assert(invoke(r, "process.tryFileLock", lock_args, 1, 1).type == ZX_NULL);
  pid_t contender = fork();
  assert(contender >= 0);
  if (!contender) {
    int other = open(path, O_RDWR | O_CLOEXEC);
    assert(other >= 0);
    int locked = flock(other, LOCK_EX | LOCK_NB);
    close(other);
    _exit(locked < 0 ? 0 : 1);
  }
  int status;
  assert(waitpid(contender, &status, 0) == contender && WEXITSTATUS(status) == 0);
  method(r, lease, "close", 1);
  method(r, lease, "close", 1);
  lease = invoke(r, "process.tryFileLock", lock_args, 1, 1);
  method(r, lease, "close", 1);
  unlink(path);
  /* Preserve exact negative/pre-epoch ns as well as present-day timestamps. */
  struct timespec before_epoch = {-1, 500000000};
  char *stamp = zx_to_utf8(r, timestamp(r, before_epoch));
  assert(!strcmp(stamp, "-500000000"));
  free(stamp);
  assert(prctl(PR_SET_CHILD_SUBREAPER, 1) == 0);
  check_owned_group(0);
  check_owned_group(1);
  ZxValue words[] = {zx_utf8(r, argv[0]), zx_utf8(r, "--descendant")};
  ZxValue keys[] = {zx_utf8(r, "timeoutMs"), zx_utf8(r, "outputLimit")};
  ZxValue values[] = {zx_number(1000), zx_number(256)};
  ZxValue capture_args[] = {zx_array(r, words, 2), zx_object(r, keys, values, 2)};
  ZxValue child = invoke(r, "process.startCapture", capture_args, 2, 1), response;
  ProcessCapture *capture = zx_userdata_data(child, &capture_class);
  pid_t leader = capture->pid;
  do {
    response = method(r, child, "poll", 1);
    if (response.type == ZX_NULL) {
      usleep(1000);
    }
  } while (response.type == ZX_NULL);
  ZxValue output = zx_get(r, response, zx_utf8(r, "output"));
  const unsigned char *data = zx_numeric_elements(output, &kind, &length);
  char pid_text[32];
  assert(length < sizeof pid_text);
  memcpy(pid_text, data, length);
  pid_text[length] = 0;
  pid_t descendant = (pid_t)strtol(pid_text, NULL, 10);
  assert(descendant > 0);
  assert(data != capture->bytes);
  capture->bytes[0] = 0;
  assert(data[0] != 0);
  assert(waitpid(descendant, &status, 0) == descendant && WIFSIGNALED(status) &&
         WTERMSIG(status) == SIGKILL);
  assert(waitpid(leader, &status, WNOHANG) < 0 && errno == ECHILD);
  method(r, child, "close", 1);
  method(r, child, "close", 1);
  words[1] = zx_utf8(r, "--escape-group");
  capture_args[0] = zx_array(r, words, 2);
  child = invoke(r, "process.startCapture", capture_args, 2, 1);
  capture = zx_userdata_data(child, &capture_class);
  leader = capture->pid;
  while (capture->used < 5) {
    method(r, child, "poll", 1);
    usleep(1000);
  }
  int forked = service_fork(r, 0);
  if (!forked) {
    method(r, child, "poll", 0);
    method(r, child, "cancel", 1);
    zx_dispose(r);
    _exit(0);
  }
  ZxValue wait_keys[] = {zx_utf8(r, "child"), zx_utf8(r, "pid")};
  ZxValue wait_values[] = {zx_utf8(r, "wait"), zx_number(forked)};
  ZxValue waited = r->call_value_service(r, zx_utf8(r, "process"),
                                         zx_object(r, wait_keys, wait_values, 2));
  assert(waited.heap->length == 2 && !waited.heap->items[0].number &&
         !waited.heap->items[1].number);
  assert(waitpid(leader, &status, WNOHANG) == 0);
  method(r, child, "cancel", 1);
  method(r, child, "close", 1);
  assert(waitpid(leader, &status, WNOHANG) < 0 && errno == ECHILD);
  assert(fd_count() == original_fds);
  snprintf(path, sizeof path, "%s/gc-reader", root);
  fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
  assert(fd >= 0 && write(fd, "gc", 2) == 2);
  close(fd);
  ZxValue gc_reader_args[] = {zx_utf8(r, path)};
  invoke(r, "process.openRegularFile", gc_reader_args, 1, 1);
  assert(fd_count() == original_fds + 1);
  assert(unlink(path) == 0);
  if (!strcmp(argv[2], "--native-only")) {
    check_fork_rejection(r);
  }
  zx_dispose(r);
  assert(fd_count() == original_fds);
  puts("PASS Linux fork, capture isolation, real files, exact EOF under mutation, link "
       "opt-in, FIFO refusal, "
       "cross-process leases, exact ns and descendant cleanup");
  fflush(stdout);
  if (!strcmp(argv[2], "--native-only")) {
    return 0;
  }

  FILE *image = fopen(argv[2], "rb");
  assert(image && !fseek(image, 0, SEEK_END));
  long size = ftell(image);
  assert(size > 0 && !fseek(image, 0, SEEK_SET));
  unsigned char *image_bytes = malloc((size_t)size);
  assert(image_bytes && fread(image_bytes, 1, (size_t)size, image) == (size_t)size);
  fclose(image);
  ZxRuntime typed = {0};
  char message[256];
  assert(zx_protected_load(&typed, image_bytes, (size_t)size, message, sizeof message));
  free(image_bytes);
  zx_process_register(&typed, NULL);
  zx_process_prepare(&typed, NULL);
  zx_initialize(&typed);
  ZxValue result;
  if (typed.program.entry >= 0) {
    ZxValue entry =
        *zx_global(&typed, typed.program.root, (uint32_t)typed.program.entry);
    assert(zx_protected_call(&typed, entry, NULL, 0, &result));
  }
  char *module = zx_to_utf8(
      &typed, typed.program.strings[typed.program.modules[typed.program.root].id]);
  ZxValue exercise = zx_export(&typed, module, "exercise");
  free(module);
  snprintf(path, sizeof path, "%s/executable-text", root);
  fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0700);
  assert(fd >= 0 && write(fd, "exit 0\n", 7) == 7);
  close(fd);
  assert(pipe(pipe_fds) == 0);
  unsigned char binary_input[] = {0, 255, 0};
  assert(write(pipe_fds[1], binary_input, 3) == 3);
  close(pipe_fds[1]);
  ZxValue typed_args[] = {zx_utf8(&typed, root), zx_utf8(&typed, argv[0]),
                          zx_number(pipe_fds[0])};
  assert(zx_protected_call(&typed, exercise, typed_args, 3, &result));
  double deadline = capture_now() + 5000;
  while (!zx_promise_settled(result) && capture_now() < deadline) {
    zx_async_pump(&typed);
    usleep(1000);
  }
  assert(zx_promise_settled(result));
  if (zx_promise_rejected(result)) {
    char *error = zx_to_utf8(&typed, zx_promise_value(result));
    fprintf(stderr, "TypeScript: %s\n", error);
    free(error);
    return 1;
  }
  check_fork_rejection(&typed);
  zx_dispose(&typed);
  assert(fcntl(pipe_fds[0], F_GETFD) >= 0);
  close(pipe_fds[0]);
  assert(fd_count() == original_fds);
  assert(waitpid(-1, &status, WNOHANG) < 0 && errno == ECHILD);
  puts("PASS saved ZX fork, sibling isolation, wait4, owned bytes, private atomic "
       "files, exclusive "
       "rename/copy, synchronous mutex, async lease rejection/serialization, owned "
       "argv/env capture, errors/cancellation/deadline");
  return 0;
}
