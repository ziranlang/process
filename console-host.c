#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "io-internal.h"
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

/* The terminal that a program was started in, taken over byte by byte. */
static struct {
  struct termios before;
  char *leave; /* What puts the picture of the terminal back. */
  size_t leave_size;
  volatile sig_atomic_t open;
  unsigned char held[4]; /* The start of a character whose end has not arrived. */
  size_t held_size;
} console;

static const int console_signals[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGWINCH};
static struct sigaction console_previous[5];

static int console_write(const char *bytes, size_t size) {
  while (size) {
    ssize_t sent = write(STDOUT_FILENO, bytes, size);
    if (sent < 0 && errno == EAGAIN) {
      struct pollfd wait = {STDOUT_FILENO, POLLOUT, 0};
      poll(&wait, 1, 1000);
    } else if (sent < 0 && errno != EINTR) {
      return 0;
    } else if (sent > 0) {
      bytes += sent;
      size -= (size_t)sent;
    }
  }
  return 1;
}

/* Safe in a signal handler. */
static void console_restore(void) {
  if (console.open) {
    console.open = 0;
    console_write(console.leave, console.leave_size);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &console.before);
  }
}

static void console_signal(int number) {
  if (number != SIGWINCH) { /* That one only ends the wait for input. */
    console_restore();
    signal(number, SIG_DFL);
    raise(number);
  }
}

static ZxValue console_close(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)r;
  (void)self;
  (void)args;
  (void)count;
  if (console.open) {
    console_restore();
    for (int i = 0; i < 5; i++) {
      sigaction(console_signals[i], &console_previous[i], NULL);
    }
    free(console.leave);
    console.leave = NULL;
    console.held_size = 0;
  }
  return zx_void();
}

/* openConsole(leave): false when there is no terminal. */
static ZxValue console_open(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  static int registered;
  (void)self;
  if (console.open) {
    io_fail(r, "openConsole", "the console is open");
  }
  if (!count || args[0].type != ZX_STRING) {
    io_fail(r, "openConsole", "what restores the terminal is text");
  }
  if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) ||
      tcgetattr(STDIN_FILENO, &console.before)) {
    return zx_boolean(0);
  }
  console.leave = zx_to_utf8_bytes(r, args[0], &console.leave_size);
  struct sigaction action = {0};
  action.sa_handler = console_signal;
  sigfillset(&action.sa_mask);
  for (int i = 0; i < 5; i++) {
    sigaction(console_signals[i], &action, &console_previous[i]);
  }
  if (!registered) {
    registered = !atexit(console_restore);
  }
  struct termios raw = console.before;
  raw.c_iflag &=
      ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
  raw.c_oflag &= ~(tcflag_t)OPOST;
  raw.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
  raw.c_cflag = (raw.c_cflag & ~(tcflag_t)(CSIZE | PARENB)) | CS8;
  raw.c_cc[VMIN] = 1;
  raw.c_cc[VTIME] = 0;
  console.open = 1;
  if (tcsetattr(STDIN_FILENO, TCSANOW, &raw)) {
    console_close(r, zx_void(), NULL, 0);
    return zx_boolean(0);
  }
  return zx_boolean(1);
}

/* consoleSize(): columns and rows, or null without a terminal. */
static ZxValue console_size(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  struct winsize size;
  (void)self;
  (void)args;
  (void)count;
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) || !size.ws_col || !size.ws_row) {
    return zx_null();
  }
  ZxValue values[] = {zx_number(size.ws_col), zx_number(size.ws_row)};
  return zx_array(r, values, 2);
}

/* How many bytes at the end are the start of a character. */
static size_t console_cut(const unsigned char *bytes, size_t size) {
  for (size_t back = 1; back <= 3 && back <= size; back++) {
    unsigned char c = bytes[size - back];
    if ((c & 0xc0) != 0x80) {
      size_t whole = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
      return whole > back ? back : 0;
    }
  }
  return 0;
}

/* readConsole(ms): the text that arrived, "" when none came or the size changed, and
 * null when the terminal is gone. */
static ZxValue console_read(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  double wait = count && args[0].type == ZX_NUMBER ? args[0].number : -1;
  if (!(wait >= 0 && wait <= INT_MAX)) {
    io_fail(r, "readConsole", "the wait is a number of milliseconds");
  }
  if (!console.open) {
    io_fail(r, "readConsole", "the console is not open");
  }
  struct pollfd input = {STDIN_FILENO, POLLIN, 0};
  int ready = poll(&input, 1, (int)wait);
  if (ready <= 0) {
    return ready < 0 && errno != EINTR ? zx_null() : zx_utf8(r, "");
  }
  unsigned char bytes[65536];
  memcpy(bytes, console.held, console.held_size);
  ssize_t got =
      read(STDIN_FILENO, bytes + console.held_size, sizeof bytes - console.held_size);
  if (got < 0 && (errno == EINTR || errno == EAGAIN)) {
    return zx_utf8(r, "");
  }
  if (got <= 0) {
    return zx_null();
  }
  size_t size = console.held_size + (size_t)got, cut = console_cut(bytes, size);
  console.held_size = cut;
  memcpy(console.held, bytes + size - cut, cut);
  return zx_utf8_bytes(r, (const char *)bytes, size - cut);
}

/* writeConsole(text) */
static ZxValue console_send(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  if (!count || args[0].type != ZX_STRING) {
    io_fail(r, "writeConsole", "only text can be written");
  }
  size_t size;
  char *bytes = zx_to_utf8_bytes(r, args[0], &size);
  int sent = console_write(bytes, size);
  free(bytes);
  return zx_boolean(sent);
}

void zx_process_console_register(ZxRuntime *r) {
  zx_register_native(r, "process.openConsole", console_open);
  zx_register_native(r, "process.closeConsole", console_close);
  zx_register_native(r, "process.consoleSize", console_size);
  zx_register_native(r, "process.readConsole", console_read);
  zx_register_native(r, "process.writeConsole", console_send);
}
