#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "io-internal.h"
#ifndef __EMSCRIPTEN__
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern char **environ;

typedef struct {
  pid_t pid, owner;
  int descriptor, reaped, closed, code;
  unsigned char *bytes;
  size_t used, limit;
  double deadline;
} ProcessCapture;

static double capture_now(void) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now)) {
    return -1;
  }
  return now.tv_sec * 1000.0 + now.tv_nsec / 1000000.0;
}

static void capture_stop(ProcessCapture *capture) {
  if (!capture->reaped && capture->pid > 0 && capture->owner == getpid()) {
    /* Kill before reaping the group leader: its PID cannot be recycled yet. */
    kill(-capture->pid, SIGKILL);
    kill(capture->pid, SIGKILL);
    int status;
    while (waitpid(capture->pid, &status, 0) < 0 && errno == EINTR) {
    }
    capture->reaped = 1;
  }
  if (capture->descriptor >= 0) {
    close(capture->descriptor);
    capture->descriptor = -1;
  }
  capture->closed = 1;
}

static void capture_finalize(void *data) {
  ProcessCapture *capture = data;
  capture_stop(capture);
  volatile unsigned char *bytes = capture->bytes;
  for (size_t i = 0; i < capture->used; i++) {
    bytes[i] = 0;
  }
  free(capture->bytes);
  free(capture);
}

static const ZxClass capture_class = {.name = "ProcessCapture",
                                      .finalize = capture_finalize};

static ZxValue capture_close(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)self;
  ProcessCapture *capture =
      zx_check_userdata(args, count, 0, &capture_class, "capture.close");
  capture_stop(capture);
  return zx_void();
}

static ZxValue capture_poll(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  ProcessCapture *capture =
      zx_check_userdata(args, count, 0, &capture_class, "capture.poll");
  if (capture->owner != getpid()) {
    io_fail(r, "capture.poll", "capture belongs to another process");
  }
  if (capture->closed) {
    io_fail(r, "capture.poll", "capture is closed");
  }
  for (unsigned turn = 0; turn < 16 && capture->descriptor >= 0; turn++) {
    double now = capture_now();
    if (now < 0 || now >= capture->deadline) {
      capture_stop(capture);
      io_fail(r, "runCapture", "deadline exceeded");
    }
    size_t remaining = capture->limit + 1 - capture->used;
    ssize_t got = read(capture->descriptor, capture->bytes + capture->used,
                       remaining < 4096 ? remaining : 4096);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      break;
    }
    if (got < 0) {
      int error = errno;
      capture_stop(capture);
      io_errno(r, "runCapture", error);
    }
    if (!got) {
      close(capture->descriptor);
      capture->descriptor = -1;
      break;
    }
    capture->used += (size_t)got;
    if (capture->used > capture->limit) {
      capture_stop(capture);
      io_fail(r, "runCapture", "output limit exceeded");
    }
  }
  if (!capture->reaped) {
    siginfo_t info = {0};
    int status;
    do {
      status = waitid(P_PID, (id_t)capture->pid, &info, WEXITED | WNOHANG | WNOWAIT);
    } while (status < 0 && errno == EINTR);
    if (status < 0) {
      int error = errno;
      capture_stop(capture);
      io_errno(r, "runCapture", error);
    }
    if (info.si_pid) {
      kill(-capture->pid, SIGKILL);
      do {
        status = waitpid(capture->pid, &capture->code, 0);
      } while (status < 0 && errno == EINTR);
      capture->reaped = 1;
      if (status < 0) {
        int error = errno;
        capture_stop(capture);
        io_errno(r, "runCapture", error);
      }
      capture->code = WIFEXITED(capture->code) ? WEXITSTATUS(capture->code)
                                               : 128 + WTERMSIG(capture->code);
    }
  }
  if (capture->reaped && capture->descriptor < 0) {
    ZxValue keys[] = {zx_utf8(r, "code"), zx_utf8(r, "output")};
    ZxValue values[] = {zx_number(capture->code),
                        zx_numeric_array(r, ZX_TA_U8, capture->bytes, capture->used)};
    return zx_object(r, keys, values, 2);
  }
  double now = capture_now();
  if (now < 0 || now >= capture->deadline) {
    capture_stop(capture);
    io_fail(r, "runCapture", "deadline exceeded");
  }
  return zx_null();
}

#define CAPTURE_WORDS 4096
#define CAPTURE_WORD_BYTES (1024 * 1024)

typedef struct {
  char *values[CAPTURE_WORDS + 1];
  size_t count, bytes;
} CaptureWords;

static void words_free(CaptureWords *words) {
  for (size_t i = 0; i < words->count; i++) {
    free(words->values[i]);
  }
  free(words);
}

static int words_add(CaptureWords *words, char *text) {
  size_t size = strlen(text) + 1;
  if (words->count >= CAPTURE_WORDS || size > CAPTURE_WORD_BYTES - words->bytes) {
    free(text);
    return 0;
  }
  words->values[words->count++] = text;
  words->bytes += size;
  return 1;
}

static char *capture_text(ZxRuntime *r, ZxValue value, int name) {
  if (value.type != ZX_STRING || value.heap->length > CAPTURE_WORD_BYTES) {
    return NULL;
  }
  size_t size;
  char *text = zx_to_utf8_bytes(r, value, &size);
  if (size > CAPTURE_WORD_BYTES || memchr(text, 0, size) ||
      (name && (!size || strchr(text, '=')))) {
    free(text);
    return NULL;
  }
  return text;
}

static void environment_remove(CaptureWords *words, const char *name) {
  size_t length = strlen(name);
  for (size_t i = 0; i < words->count;) {
    if (!strncmp(words->values[i], name, length) && words->values[i][length] == '=') {
      words->bytes -= strlen(words->values[i]) + 1;
      free(words->values[i]);
      memmove(words->values + i, words->values + i + 1,
              (words->count - i) * sizeof *words->values);
      words->count--;
    } else {
      i++;
    }
  }
}

static int capture_pipe(int descriptors[2]) {
  if (pipe2(descriptors, O_CLOEXEC)) {
    return -1;
  }
  for (size_t i = 0; i < 2; i++) {
    if (descriptors[i] <= STDERR_FILENO) {
      int fd = fcntl(descriptors[i], F_DUPFD_CLOEXEC, 3);
      if (fd < 0) {
        int error = errno;
        close(descriptors[0]);
        close(descriptors[1]);
        errno = error;
        return -1;
      }
      close(descriptors[i]);
      descriptors[i] = fd;
    }
  }
  return 0;
}

/* Prepare PATH before fork; the child performs only async-signal-safe calls.
   execve never substitutes a shell for executable text without an interpreter. */
static int capture_candidates(CaptureWords *paths, CaptureWords *arguments,
                              CaptureWords *environment) {
  const char *program = arguments->values[0];
  if (strchr(program, '/')) {
    char *copy = strdup(program);
    return !copy ? ENOMEM : words_add(paths, copy) ? 0 : E2BIG;
  }
  const char *path = NULL;
  for (size_t i = 0; i < environment->count; i++) {
    if (!strncmp(environment->values[i], "PATH=", 5)) {
      path = environment->values[i] + 5;
      break;
    }
  }
  if (!path) {
    return ENOENT;
  }
  for (;;) {
    const char *end = strchr(path, ':');
    size_t length = end ? (size_t)(end - path) : strlen(path);
    char candidate[8192];
    if (length + strlen(program) + 2 > sizeof candidate) {
      return ENAMETOOLONG;
    }
    if (length) {
      memcpy(candidate, path, length);
      candidate[length] = '/';
      length++;
    }
    strcpy(candidate + length, program);
    char *copy = strdup(candidate);
    if (!copy) {
      return ENOMEM;
    }
    if (!words_add(paths, copy)) {
      return E2BIG;
    }
    if (!end) {
      return 0;
    }
    path = end + 1;
  }
}

static int spawn_owned(pid_t *pid, int descriptors[2], CaptureWords *arguments,
                       CaptureWords *environment) {
  CaptureWords *paths = calloc(1, sizeof *paths);
  if (!paths) {
    return ENOMEM;
  }
  int error = capture_candidates(paths, arguments, environment);
  if (error) {
    words_free(paths);
    return error;
  }
  int reports[2];
  if (capture_pipe(reports)) {
    error = errno;
    words_free(paths);
    return error;
  }
  int sink = open("/dev/null", O_RDWR | O_CLOEXEC);
  if (sink >= 0 && sink <= STDERR_FILENO) {
    int next = fcntl(sink, F_DUPFD_CLOEXEC, 3);
    error = errno;
    close(sink);
    sink = next;
  }
  if (sink < 0) {
    if (!error) {
      error = errno;
    }
    close(reports[0]);
    close(reports[1]);
    words_free(paths);
    return error;
  }
  sigset_t blocked, previous, empty;
  sigfillset(&blocked);
  sigemptyset(&empty);
  struct sigaction defaults = {0};
  defaults.sa_handler = SIG_DFL;
  sigemptyset(&defaults.sa_mask);
  if (sigprocmask(SIG_SETMASK, &blocked, &previous)) {
    error = errno;
    close(sink);
    close(reports[0]);
    close(reports[1]);
    words_free(paths);
    return error;
  }
  pid_t child = fork();
  if (!child) {
    close(reports[0]);
    error = 0;
    if (setpgid(0, 0) || dup2(sink, STDIN_FILENO) < 0 ||
        dup2(sink, STDERR_FILENO) < 0 || dup2(descriptors[1], STDOUT_FILENO) < 0 ||
        sigaction(SIGPIPE, &defaults, NULL) || sigaction(SIGINT, &defaults, NULL) ||
        sigaction(SIGTERM, &defaults, NULL) || sigprocmask(SIG_SETMASK, &empty, NULL)) {
      error = errno;
    }
    close(sink);
    close(descriptors[0]);
    close(descriptors[1]);
    if (!error) {
      int denied = 0;
      for (size_t i = 0; i < paths->count; i++) {
        execve(paths->values[i], arguments->values, environment->values);
        error = errno;
        if (error != ENOENT && error != ENOTDIR && error != EACCES) {
          break;
        }
        if (error == EACCES) {
          denied = 1;
        }
        if (i + 1 == paths->count && denied) {
          error = EACCES;
        }
      }
    }
    ssize_t sent;
    do {
      sent = write(reports[1], &error, sizeof error);
    } while (sent < 0 && errno == EINTR);
    _exit(127);
  }
  error = child < 0 ? errno : 0;
  sigprocmask(SIG_SETMASK, &previous, NULL);
  close(sink);
  close(reports[1]);
  if (child > 0) {
    *pid = child;
    unsigned char *bytes = (unsigned char *)&error;
    size_t used = 0;
    while (used < sizeof error) {
      ssize_t got = read(reports[0], bytes + used, sizeof error - used);
      if (got < 0 && errno == EINTR) {
        continue;
      }
      if (got < 0) {
        error = errno;
        break;
      }
      if (!got) {
        if (used) {
          error = EIO;
        }
        break;
      }
      used += (size_t)got;
    }
  }
  close(reports[0]);
  words_free(paths);
  return error;
}

static ZxValue capture_start(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  if (count < 2 || args[0].type != ZX_ARRAY || !args[0].heap->length ||
      args[0].heap->length > 256 || args[1].type != ZX_OBJECT) {
    io_fail(r, "startCapture", "expected 1..256 argv words and options");
  }
  ZxValue timeout = zx_get(r, args[1], zx_utf8(r, "timeoutMs")),
          output = zx_get(r, args[1], zx_utf8(r, "outputLimit"));
  ZxValue unset = zx_get(r, args[1], zx_utf8(r, "unsetEnvironment")),
          environment = zx_get(r, args[1], zx_utf8(r, "environment"));
  ZxValue limits[] = {timeout, output};
  size_t milliseconds = io_limit(r, limits, 2, 0, "startCapture", 2147483647),
         limit = io_limit(r, limits, 2, 1, "startCapture", PROCESS_IO_LIMIT);
  if (!milliseconds || !limit || (unset.type != ZX_VOID && unset.type != ZX_ARRAY) ||
      (environment.type != ZX_VOID && environment.type != ZX_OBJECT)) {
    io_fail(r, "startCapture", "invalid capture options");
  }
  CaptureWords *arguments = calloc(1, sizeof *arguments), *env = calloc(1, sizeof *env);
  if (!arguments || !env) {
    free(arguments);
    free(env);
    io_errno(r, "startCapture", ENOMEM);
  }
  int error = EINVAL;
  for (size_t i = 0; i < args[0].heap->length; i++) {
    char *word = capture_text(r, args[0].heap->items[i], 0);
    if (!word || (!i && !*word)) {
      free(word);
      goto invalid;
    }
    if (!words_add(arguments, word)) {
      goto invalid;
    }
  }
  for (char **entry = environ; entry && *entry; entry++) {
    char *word = strdup(*entry);
    if (!word) {
      error = ENOMEM;
      goto invalid;
    }
    if (!words_add(env, word)) {
      goto invalid;
    }
  }
  if (unset.type == ZX_ARRAY) {
    if (unset.heap->length > CAPTURE_WORDS) {
      goto invalid;
    }
    for (size_t i = 0; i < unset.heap->length; i++) {
      char *name = capture_text(r, unset.heap->items[i], 1);
      if (!name) {
        goto invalid;
      }
      environment_remove(env, name);
      free(name);
    }
  }
  if (environment.type == ZX_OBJECT) {
    if (environment.heap->length > CAPTURE_WORDS) {
      goto invalid;
    }
    for (size_t i = 0; i < environment.heap->length; i++) {
      char *name = capture_text(r, environment.heap->keys[i], 1),
           *value = capture_text(r, environment.heap->items[i], 0);
      if (!name || !value) {
        free(name);
        free(value);
        goto invalid;
      }
      size_t length = strlen(name) + strlen(value) + 2;
      char *word = malloc(length);
      if (!word) {
        free(name);
        free(value);
        error = ENOMEM;
        goto invalid;
      }
      snprintf(word, length, "%s=%s", name, value);
      environment_remove(env, name);
      free(name);
      free(value);
      if (!words_add(env, word)) {
        goto invalid;
      }
    }
  }
  double now = capture_now();
  if (now < 0) {
    error = errno;
    goto invalid;
  }
  ProcessCapture *capture = calloc(1, sizeof *capture);
  if (!capture) {
    error = ENOMEM;
    goto invalid;
  }
  capture->descriptor = -1;
  capture->owner = getpid();
  capture->limit = limit;
  capture->deadline = now + milliseconds;
  capture->bytes = malloc(limit + 1);
  if (!capture->bytes) {
    free(capture);
    error = ENOMEM;
    goto invalid;
  }
  int descriptors[2];
  if (capture_pipe(descriptors)) {
    error = errno;
    capture_finalize(capture);
    goto invalid;
  }
  int flags = fcntl(descriptors[0], F_GETFL);
  if (flags < 0 || fcntl(descriptors[0], F_SETFL, flags | O_NONBLOCK)) {
    error = errno;
    close(descriptors[0]);
    close(descriptors[1]);
    capture_finalize(capture);
    goto invalid;
  }
  error = spawn_owned(&capture->pid, descriptors, arguments, env);
  close(descriptors[1]);
  if (error) {
    close(descriptors[0]);
    capture_finalize(capture);
    goto invalid;
  }
  capture->descriptor = descriptors[0];
  words_free(arguments);
  words_free(env);
  ZxValue methods = zx_object(r, NULL, NULL, 0);
  io_bind(r, methods, "poll", capture_poll);
  io_bind(r, methods, "close", capture_close);
  io_bind(r, methods, "cancel", capture_close);
  return zx_userdata(r, &capture_class, capture, methods);
invalid:
  words_free(arguments);
  words_free(env);
  io_errno(r, "startCapture", error);
}
#else
static ZxValue capture_start(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  (void)args;
  (void)count;
  io_fail(r, "startCapture", "host child processes unavailable");
}
#endif
void zx_process_capture_register(ZxRuntime *r) {
  zx_register_native(r, "process.startCapture", capture_start);
}
