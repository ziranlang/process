#include <limits.h>

/* Exercise the service rather than the libc wrappers used to inspect results. */
static ZxValue path_request(ZxRuntime *r, const char *op, const char *path, int error) {
  ZxValue keys[] = {zx_utf8(r, "file"), zx_utf8(r, "path")};
  ZxValue args[] = {zx_utf8(r, op), zx_utf8(r, path)};
  ZxValue result =
      r->call_value_service(r, zx_utf8(r, "process"), zx_object(r, keys, args, 2));
  ZxValue failure = zx_get(r, result, zx_utf8(r, "error"));
  if (error) {
    ZxValue code = zx_get(r, failure, zx_utf8(r, "errno"));
    assert(code.type == ZX_NUMBER && code.number == -error);
  } else {
    assert(failure.type == ZX_VOID);
  }
  return zx_get(r, result, zx_utf8(r, "value"));
}

static void check_directory_error(ZxRuntime *r, int fd, const char *op, double length,
                                  double hi, int error) {
  ZxValue keys[] = {zx_utf8(r, "file"), zx_utf8(r, "fd"), zx_utf8(r, "length"),
                    zx_utf8(r, "lo"), zx_utf8(r, "hi"), zx_utf8(r, "whence")};
  ZxValue args[] = {zx_utf8(r, op), zx_number(fd), zx_number(length),
                    zx_number(0), zx_number(hi), zx_number(0)};
  ZxValue result = r->call_value_service(r, zx_utf8(r, "process"), zx_object(r, keys, args, 6));
  ZxValue failure = zx_get(r, result, zx_utf8(r, "error"));
  ZxValue code = zx_get(r, failure, zx_utf8(r, "errno"));
  assert(code.type == ZX_NUMBER && code.number == -error);
}

static void check_file_paths(ZxRuntime *r, const char *root) {
  char dir[PATH_MAX], file[PATH_MAX], link[PATH_MAX];
  assert(snprintf(dir, sizeof dir, "%s/clock", root) < (int)sizeof dir);
  assert(snprintf(file, sizeof file, "%s/page", dir) < (int)sizeof file);
  assert(snprintf(link, sizeof link, "%s/alias", root) < (int)sizeof link);
  path_request(r, "mkdir", dir, 0);
  assert(!close(open(file, O_CREAT | O_EXCL | O_WRONLY, 0600)));
  const struct timespec stamps[] = {{1234567890, 123456789}, {1700000000, 987654321}};
  assert(!utimensat(AT_FDCWD, file, stamps, 0));
  struct stat info;
  assert(!stat(file, &info));
  ZxValue stats = path_request(r, "stat", file, 0);
  const char *names[] = {"atimeSec", "atimeNs",  "mtimeSec",
                         "mtimeNs",  "ctimeSec", "ctimeNs"};
  const long fields[] = {info.st_atim.tv_sec, info.st_atim.tv_nsec,
                         info.st_mtim.tv_sec, info.st_mtim.tv_nsec,
                         info.st_ctim.tv_sec, info.st_ctim.tv_nsec};
  for (unsigned i = 0; i < sizeof fields / sizeof *fields; i++) {
    ZxValue value = zx_get(r, stats, zx_utf8(r, names[i]));
    assert(value.type == ZX_NUMBER && value.number == fields[i]);
  }
  int fd = open(file, O_RDONLY);
  assert(fd >= 0);
  check_directory_error(r, fd, "fd:getdents64", -1, 0, EINVAL);
  check_directory_error(r, fd, "fd:getdents64", 10.5, 0, EINVAL);
  check_directory_error(r, fd, "fd:getdents64", 16385, 0, EINVAL);
  check_directory_error(r, fd, "fd:getdents64", 16384, 0, ENOTDIR);
  check_directory_error(r, fd, "fd:dirseek", 0, 0, ENOTDIR);
  check_directory_error(r, fd, "fd:dirseek", 0, 4294967296.0, EINVAL);
  assert(close(fd) == 0);
  assert(!symlink(dir, link));
  path_request(r, "rmdir", file, ENOTDIR);
  path_request(r, "rmdir", link, ENOTDIR);
  path_request(r, "rmdir", dir, ENOTEMPTY);
  path_request(r, "unlink", link, 0);
  path_request(r, "unlink", file, 0);
  path_request(r, "rmdir", dir, 0);
  path_request(r, "rmdir", dir, ENOENT);
  puts("PASS exact stat times and empty-directory removal");
}
