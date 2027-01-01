// Process bindings for Ziran: argv, environment, executable path and
// child spawn/poll for Linux and Android hosts. A browser supplies the
// arguments and files of its page and has no child processes.

#include "arguments.h"
#include "child-wait.h"
#include "io-internal.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <math.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "platform-host.h"
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include "file-host.h"
#include "platform/web/service.h"

/* Keep paths and byte buffers in the same filesystem as the Wasm program.
 * The embedding page still supplies arguments, environment and exit status. */
static ZxValue page_process(ZxRuntime *r, void *state, ZxValue request) {
  (void)state;
  if (request.type == ZX_OBJECT) {
    ZxValue file = zx_get(r, request, zx_utf8(r, "file"));
    if (file.type == ZX_STRING) {
      char *operation = zx_to_utf8(r, file);
      ZxValue reply = process_file(r, request, operation);
      free(operation);
      return reply;
    }
  }
  return zx_web_forward_value_service(zx_utf8(r, "process"), request);
}

extern const char zx_app_root[];

EM_JS_DEPS(process_web_dependencies, "$lengthBytesUTF8,$stringToUTF8");

/* Writes the page path and each `arg` query parameter as NUL-ended words
   when they fit in capacity bytes. Returns their byte count. */
EM_JS(size_t, page_arguments, (char *bytes, size_t capacity), {
  const page = globalThis.location;
  const words = [page.pathname].concat(new URLSearchParams(page.search).getAll("arg"));
  let text = "";
  for (const word of words) {
    text += word.replaceAll("\0", "") + "\0";
  }
  const size = lengthBytesUTF8(text);
  if (size < capacity) {
    stringToUTF8(text, bytes, capacity);
  }
  return size;
});
#endif

#define SECRET_LIMIT 1024

static struct termios secret_terminal;
static volatile sig_atomic_t secret_restore;
static const int secret_signals[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM};

static char *self_executable(void) {
  static char path[4096];
  ssize_t length = readlink("/proc/self/exe", path, sizeof path - 1);
  if (length <= 0) {
    return NULL;
  }
  path[length] = 0;
  return path;
}

static ZxValue method_argv(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)fn;
  (void)args;
  (void)count;
#ifdef __EMSCRIPTEN__
  size_t size = page_arguments(NULL, 0);
  char *bytes = malloc(size + 1);
  if (!bytes) {
    zx_error("argv: out of memory");
  }
  page_arguments(bytes, size + 1);
  ZxValue words = process_words(r, bytes, size);
  free(bytes);
  return words;
#else
  return process_arguments(r);
#endif
}

static ZxValue method_exe_path(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                               size_t count) {
  (void)fn;
  (void)args;
  (void)count;
  const char *path = self_executable();
  return path ? zx_utf8(r, path) : zx_null();
}

static ZxValue environment_value(ZxRuntime *r, const ZxValue *args, size_t count,
                                 int empty_is_null) {
  char *name = zx_check_string(r, args, count, 0, NULL, "env");
  const char *value = getenv(name);
  free(name);
  return value && (*value || !empty_is_null) ? zx_utf8(r, value) : zx_null();
}

static ZxValue method_env(ZxRuntime *r, ZxValue fn, const ZxValue *args, size_t count) {
  (void)fn;
  return environment_value(r, args, count, 0);
}

static ZxValue method_env_value(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  (void)fn;
  return environment_value(r, args, count, 1);
}

static const ZxClass children_class = {.name = "process.children",
                                       .finalize = process_children_close};

static ProcessChildren *native_children(ZxValue fn) {
  return zx_userdata_data(fn.heap->items[0], &children_class);
}

static ZxValue method_spawn(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "spawn");
  if (count < 2 || (args[1].type != ZX_ARRAY && args[1].type != ZX_VOID &&
                    args[1].type != ZX_NULL)) {
    free(path);
    zx_error("spawn needs an argument array");
  }
  const char *argv[256] = {path};
  size_t used = 1;
  if (args[1].type == ZX_ARRAY) {
    uint32_t length = args[1].heap->length;
    if (length > 254) {
      length = 254;
    }
    for (uint32_t i = 0; i < length; i++) {
      size_t bytes;
      char *word = zx_to_utf8_bytes(r, args[1].heap->items[i], &bytes);
      argv[used++] = word;
    }
  }
  ProcessChild *entry = malloc(sizeof *entry);
  pid_t child = entry ? fork() : -1;
  if (child == 0) {
    execvp(path, (char *const *)argv);
    _exit(127);
  }
  for (size_t i = 1; i < used; i++) {
    free((void *)argv[i]);
  }
  free(path);
  if (child < 0) {
    free(entry);
    return zx_number(-1);
  }
  process_track(native_children(fn), entry, child);
  return zx_number((double)child);
}

static ZxValue native_wait(ZxValue fn, double pid, int options) {
  if (!(pid > 0 && pid <= INT_MAX && pid == floor(pid))) {
    return zx_number(-2);
  }
  int status = 0;
  pid_t done = process_wait(native_children(fn), (pid_t)pid, &status, options);
  if (!done) {
    return zx_number(-1);
  }
  if (done < 0) {
    return zx_number(errno == ECHILD ? -2 : -3);
  }
  if (WIFEXITED(status)) {
    return zx_number(WEXITSTATUS(status));
  }
  if (WIFSIGNALED(status)) {
    return zx_number(128 + WTERMSIG(status));
  }
  return zx_number(-3);
}

static ZxValue method_poll(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)r;
  return native_wait(fn, zx_check_number(args, count, 0, "poll"), WNOHANG);
}

static ZxValue method_wait(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)r;
  return native_wait(fn, zx_check_number(args, count, 0, "wait"), 0);
}

static ZxValue method_access(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "access");
  int result = access(path, F_OK);
  free(path);
  return zx_number(result);
}

static ZxValue method_mkdir(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "mkdir");
  int result = mkdir(path, 0777);
  free(path);
  return zx_number(result);
}

static ZxValue method_unlink(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)fn;
  char *path = zx_check_string(r, args, count, 0, NULL, "unlink");
  int result = unlink(path);
  free(path);
  return zx_number(result);
}

static ZxValue method_rename(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)fn;
  char *from = zx_check_string(r, args, count, 0, NULL, "rename");
  char *to = zx_check_string(r, args, count, 1, NULL, "rename");
  int result = rename(from, to);
  free(from);
  free(to);
  return zx_number(result);
}

#define TEXT_LIMIT (16 * 1024 * 1024)

static ZxValue method_read_text(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  (void)fn;
  if (count != 2 || args[0].type != ZX_STRING || args[1].type != ZX_NUMBER ||
      !(args[1].number >= 0 && args[1].number <= TEXT_LIMIT)) {
    zx_error("readText needs a path and a byte limit up to 16 MiB");
  }
  size_t limit = (size_t)args[1].number;
  char *path = zx_check_string(r, args, count, 0, NULL, "readText");
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
  int missing = fd < 0 && errno == ENOENT;
  free(path);
  if (fd < 0) {
    return missing ? zx_null() : zx_void();
  }
  struct stat info;
  char *buffer = NULL;
  size_t used = 0;
  int ok = !fstat(fd, &info) && S_ISREG(info.st_mode) && info.st_size >= 0 &&
           (unsigned long long)info.st_size <= limit &&
           (buffer = malloc(limit + 1)) != NULL;
  while (ok) {
    ssize_t got = read(fd, buffer + used, limit + 1 - used);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0) {
      ok = 0;
    } else if (got == 0) {
      break;
    } else {
      used += (size_t)got;
      ok = used <= limit;
    }
  }
  close(fd);
  ZxValue result = ok ? zx_utf8_bytes(r, buffer, used) : zx_void();
  if (buffer) {
    volatile char *wipe = buffer;
    for (size_t i = 0; i < used && i <= limit; i++) {
      wipe[i] = 0;
    }
    free(buffer);
  }
  return result;
}

static ZxValue method_read_input(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                 size_t count) {
  (void)fn;
  if (count != 1 || args[0].type != ZX_NUMBER ||
      !(args[0].number >= 0 && args[0].number <= TEXT_LIMIT)) {
    zx_error("readInput needs a byte limit up to 16 MiB");
  }
  size_t limit = (size_t)args[0].number, used = 0;
  char *buffer = malloc(limit + 1);
  int ok = buffer != NULL;
  while (ok) {
    ssize_t got = read(STDIN_FILENO, buffer + used, limit + 1 - used);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got < 0) {
      ok = 0;
    } else if (got == 0) {
      break;
    } else {
      used += (size_t)got;
      ok = used <= limit;
    }
  }
  ZxValue result = ok ? zx_utf8_bytes(r, buffer, used) : zx_void();
  if (buffer) {
    volatile char *wipe = buffer;
    for (size_t i = 0; i < used && i <= limit; i++) {
      wipe[i] = 0;
    }
    free(buffer);
  }
  return result;
}

/* Keep the status bindings available for callers of the raw natives. */
static ZxValue method_access_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  return zx_boolean(method_access(r, fn, args, count).number == 0);
}

static ZxValue method_mkdir_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                               size_t count) {
  return zx_boolean(method_mkdir(r, fn, args, count).number == 0);
}

static ZxValue method_unlink_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  return zx_boolean(method_unlink(r, fn, args, count).number == 0);
}

static ZxValue method_rename_ok(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                size_t count) {
  return zx_boolean(method_rename(r, fn, args, count).number == 0);
}

static ZxValue method_exit(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                           size_t count) {
  (void)r;
  (void)fn;
  int status = (int)zx_check_number(args, count, 0, "exit");
  zx_exit(status);
}

static void restore_terminal_on_signal(int signal_number) {
  if (secret_restore) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &secret_terminal);
    (void)!write(STDERR_FILENO, "\n", 1);
  }
  _exit(128 + signal_number);
}

static int read_byte(unsigned char *byte) {
  for (;;) {
    ssize_t count = read(STDIN_FILENO, byte, 1);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    return count == 1;
  }
}

static int read_secret_line(unsigned char *buffer, size_t *used, int terminal) {
  *used = 0;
  for (;;) {
    unsigned char byte;
    if (!read_byte(&byte)) {
      return *used > 0;
    }
    if (byte == 0 || byte == 3 || byte == 4) {
      return 0;
    }
    if (terminal && (byte == 8 || byte == 127)) {
      if (*used) {
        buffer[--*used] = 0;
      }
      continue;
    }
    if (terminal && byte == 21) {
      memset(buffer, 0, SECRET_LIMIT);
      *used = 0;
      continue;
    }
    if (byte == '\n' || (terminal && byte == '\r')) {
      if (*used && buffer[*used - 1] == '\r') {
        buffer[--*used] = 0;
      }
      return 1;
    }
    if (*used + 1 >= SECRET_LIMIT) {
      return 0;
    }
    buffer[(*used)++] = byte;
  }
}

static ZxValue method_read_secret(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                  size_t count) {
  (void)fn;
  char *prompt = zx_check_string(r, args, count, 0, NULL, "readSecret");
  int terminal = isatty(STDIN_FILENO);
  struct sigaction previous[4];
  if (terminal) {
    struct termios quiet;
    if (tcgetattr(STDIN_FILENO, &secret_terminal)) {
      free(prompt);
      return zx_null();
    }
    struct sigaction action = {0};
    action.sa_handler = restore_terminal_on_signal;
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < 4; i++) {
      sigaction(secret_signals[i], &action, &previous[i]);
    }
    secret_restore = 1;
    quiet = secret_terminal;
    quiet.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    quiet.c_cc[VMIN] = 1;
    quiet.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &quiet)) {
      secret_restore = 0;
      for (int i = 0; i < 4; i++) {
        sigaction(secret_signals[i], &previous[i], NULL);
      }
      free(prompt);
      return zx_null();
    }
    (void)!write(STDERR_FILENO, prompt, strlen(prompt));
  }
  free(prompt);
  unsigned char buffer[SECRET_LIMIT] = {0};
  size_t used = 0;
  int ok = read_secret_line(buffer, &used, terminal);
  if (terminal) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &secret_terminal);
    secret_restore = 0;
    for (int i = 0; i < 4; i++) {
      sigaction(secret_signals[i], &previous[i], NULL);
    }
    (void)!write(STDERR_FILENO, "\n", 1);
  }
  ZxValue result = ok ? zx_utf8_bytes(r, (const char *)buffer, used) : zx_null();
  volatile unsigned char *wipe = buffer;
  for (size_t i = 0; i < sizeof buffer; i++) {
    wipe[i] = 0;
  }
  return result;
}

static ZxValue method_write_error(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                  size_t count) {
  (void)fn;
  if (count < 1 || args[0].type != ZX_STRING) {
    zx_error("writeError needs a string");
  }
  size_t length = 0;
  char *text = zx_to_utf8_bytes(r, args[0], &length);
  size_t written = 0;
  while (written < length) {
    ssize_t result = write(STDERR_FILENO, text + written, length - written);
    if (result < 0 && errno == EINTR) {
      continue;
    }
    if (result <= 0) {
      break;
    }
    written += (size_t)result;
  }
  free(text);
  return zx_boolean(written == length);
}

static ZxValue method_write_new_text(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                                     size_t count) {
  (void)fn;
  if (count != 2 || args[0].type != ZX_STRING || args[1].type != ZX_STRING) {
    zx_error("writeNewText needs a path and text");
  }
  size_t path_size = 0, length = 0;
  char *path = zx_to_utf8_bytes(r, args[0], &path_size);
  char *text = zx_to_utf8_bytes(r, args[1], &length);
  int fd = path_size && strlen(path) == path_size && length <= 16777216
               ? open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)
               : -1;
  int ok = fd >= 0;
  size_t written = 0;
  while (ok && written < length) {
    ssize_t got = write(fd, text + written, length - written);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      ok = 0;
    } else {
      written += (size_t)got;
    }
  }
  if (fd >= 0) {
    if (ok) {
      int status;
      do {
        status = fsync(fd);
      } while (status < 0 && errno == EINTR);
      ok = status == 0;
    }
    if (close(fd) != 0) {
      ok = 0;
    }
    if (!ok) {
      unlink(path);
    }
  }
  volatile char *wipe = text;
  for (size_t i = 0; i < length; i++) {
    wipe[i] = 0;
  }
  free(text);
  free(path);
  return zx_boolean(ok);
}

static ZxValue method_sleep(ZxRuntime *r, ZxValue fn, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)fn;
  if (count != 1 || args[0].type != ZX_NUMBER || !isfinite(args[0].number) ||
      args[0].number < 0 || args[0].number > 60000) {
    zx_error("sleep needs milliseconds from 0 to 60000");
  }
  double milliseconds = args[0].number;
  struct timespec delay = {(time_t)(milliseconds / 1000),
                           (long)(fmod(milliseconds, 1000) * 1000000)};
  int status;
  do {
    status = nanosleep(&delay, &delay);
  } while (status < 0 && errno == EINTR);
  return zx_boolean(status == 0);
}

void zx_process_register(ZxRuntime *r, void *host) {
  (void)host;
  zx_process_files_register(r);
  zx_process_folders_register(r);
  zx_process_console_register(r);
  zx_process_capture_register(r);
#ifdef __EMSCRIPTEN__
  zx_web_register_value_service("process", page_process, NULL, NULL);
  /* Relative paths start in the folder of the bundled files. A build without
     files has no such folder and keeps the root directory. */
  if (zx_app_root[0] && chdir(zx_app_root) && errno != ENOENT) {
    zx_error("process: cannot enter %s", zx_app_root);
  }
#endif
  zx_register_native(r, "process.writeNewText", method_write_new_text);
  zx_register_native(r, "process.sleep", method_sleep);
  zx_register_native(r, "process.platform", process_platform);
  zx_register_native(r, "process.heapBytes", process_heap_bytes);
  zx_register_native(r, "process.argv", method_argv);
  zx_register_native(r, "process.exePath", method_exe_path);
  zx_register_native(r, "process.env", method_env);
  zx_register_native(r, "process.envValue", method_env_value);
  ProcessChildren *children = calloc(1, sizeof *children);
  if (!children) {
    zx_error("cannot allocate process child table");
  }
  ZxValue table = zx_userdata(r, &children_class, children, zx_void());
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  zx_register_native_with_captures(r, "process.spawn", method_spawn, &table, 1);
  zx_register_native_with_captures(r, "process.poll", method_poll, &table, 1);
  zx_register_native_with_captures(r, "process.wait", method_wait, &table, 1);
  r->roots = roots.parent;
  zx_register_native(r, "process.exit", method_exit);
  zx_register_native(r, "process.readSecret", method_read_secret);
  zx_register_native(r, "process.writeError", method_write_error);
  zx_register_native(r, "process.readText", method_read_text);
  zx_register_native(r, "process.readInput", method_read_input);
  zx_register_native(r, "process.access", method_access);
  zx_register_native(r, "process.accessOk", method_access_ok);
  zx_register_native(r, "process.mkdir", method_mkdir);
  zx_register_native(r, "process.mkdirOk", method_mkdir_ok);
  zx_register_native(r, "process.unlink", method_unlink);
  zx_register_native(r, "process.unlinkOk", method_unlink_ok);
  zx_register_native(r, "process.rename", method_rename);
  zx_register_native(r, "process.renameOk", method_rename_ok);
}
