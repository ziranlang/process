#define _POSIX_C_SOURCE 200809L
#include "../executable-host.h"
#include <assert.h>
#include <fcntl.h>

/* Run inside a private temporary directory. */
typedef struct {
  const char **expected;
  int stop;
} Matches;

static int check(const char *path, void *ctx) {
  Matches *m = ctx;
  assert(*m->expected && !strcmp(*m->expected, path));
  ++m->expected;
  return m->stop;
}

int main(void) {
  assert(mkdir("bin", 0700) == 0);
  int fd = open("tool", O_CREAT | O_EXCL | O_WRONLY, 0700);
  assert(fd >= 0 && !close(fd));
  assert(!chmod("tool", 0700));
  assert(!symlink("../tool", "bin/tool"));
  assert(!symlink("missing", "broken"));
  assert(!zx_process_executable("broken") && !zx_process_executable("bin"));
  const char *all[] = {"tool", "bin/tool", "./bin/tool", "bin/tool", "tool", NULL};
  Matches m = {all, 0};
  assert(!zx_process_find_executables("tool", ":bin:~//./bin:bin/:", "/unused", ".",
                                      check, &m));
  assert(!*m.expected);
  const char *one[] = {"./bin/tool", NULL};
  m = (Matches){one, 1};
  assert(!zx_process_find_executables(".//bin/./tool", NULL, ".", NULL, check, &m));
  assert(!*m.expected);
  m = (Matches){one, 1};
  assert(!zx_process_find_executables("tool", "./bin:bin", NULL, NULL, check, &m));
  assert(!*m.expected);
  assert(zx_process_find_executables("tool", NULL, ".", NULL, check, &m) == ENOENT);
  assert(!chmod("tool", 0600));
  assert(!zx_process_find_executables("tool", ":bin", ".", NULL, check, &m));
  assert(!unlink("tool") && !unlink("bin/tool") && !unlink("broken") && !rmdir("bin"));
}
