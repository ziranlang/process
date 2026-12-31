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
