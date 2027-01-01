#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "folders-host.h"
#include "io-internal.h"

/* What a walk found, outside the ZX heap: an exception must not skip its cleanup. */
typedef struct {
  char *bytes;
  size_t size, room, problems;
  int failed;
} Found;

static int never(void *context) {
  (void)context;
  return 0;
}

/* Each record is the kind, the error number, and the path with its zero byte. */
static int keep(void *context, const char *path, size_t size, int kind, int error) {
  Found *found = context;
  size_t need = 2 * sizeof(int) + size + 1;
  if (found->room - found->size < need) {
    size_t room = (found->room + need) * 2;
    char *grown = realloc(found->bytes, room);
    if (!grown) {
      found->failed = 1;
      return 0;
    }
    found->bytes = grown;
    found->room = room;
  }
  char *at = found->bytes + found->size;
  memcpy(at, &kind, sizeof kind);
  memcpy(at + sizeof kind, &error, sizeof error);
  memcpy(at + 2 * sizeof(int), path, size + 1);
  found->size += need;
  return 1;
}

static ZxValue record(ZxRuntime *r, const char *a, ZxValue x, const char *b,
                      ZxValue y) {
  ZxValue keys[] = {zx_utf8(r, a), zx_utf8(r, b)}, values[] = {x, y};
  return zx_object(r, keys, values, 2);
}

/* walkFolder(path, depth, folders, entries, follow, skipHidden) */
static ZxValue walk_folder(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  static const char call[] = "walkFolder";
  ZxProcessWalkOptions options = {
      .max_depth = io_limit(r, args, count, 1, call, UINT32_MAX),
      .max_directories = io_limit(r, args, count, 2, call, UINT32_MAX),
      .max_entries = io_limit(r, args, count, 3, call, UINT32_MAX),
      .follow = io_follow(r, args, count, 4, call),
      .prune_hidden = io_follow(r, args, count, 5, call)};
  Found found = {0};
  ZxProcessWalkOutput out = {&found, never, keep};
  char *path = io_string(r, args, count, 0, call);
  int result = zx_process_walk(path, &options, &out);
  int error = found.failed ? ENOMEM : errno;
  free(path);
  if (result == ZX_WALK_FAILED || found.failed) {
    free(found.bytes);
    io_errno(r, call, error);
  }
  ZxValue entries = zx_array(r, NULL, 0), problems = zx_array(r, NULL, 0);
  size_t entry = 0, problem = 0;
  for (size_t at = 0; at < found.size;) {
    int kind, code;
    memcpy(&kind, found.bytes + at, sizeof kind);
    memcpy(&code, found.bytes + at + sizeof kind, sizeof code);
    const char *name = found.bytes + at + 2 * sizeof(int);
    at += 2 * sizeof(int) + strlen(name) + 1;
    if (kind == ZX_WALK_PROBLEM) {
      zx_set(
          r, problems, zx_number((double)problem++),
          record(r, "path", zx_utf8(r, name), "message", zx_utf8(r, strerror(code))));
    } else {
      zx_set(r, entries, zx_number((double)entry++),
             record(r, "path", zx_utf8(r, name), "folder",
                    zx_boolean(kind == ZX_WALK_DIRECTORY)));
    }
  }
  free(found.bytes);
  ZxValue keys[] = {zx_utf8(r, "entries"), zx_utf8(r, "problems"),
                    zx_utf8(r, "truncated")};
  ZxValue values[] = {entries, problems, zx_boolean(result == ZX_WALK_TRUNCATED)};
  return zx_object(r, keys, values, 3);
}

/* copyPath(from, to, recursive) */
static ZxValue copy_path(ZxRuntime *r, ZxValue self, const ZxValue *args,
                         size_t count) {
  (void)self;
  static const char call[] = "copyPath";
  static const char *const messages[] = {
      [ZX_COPY_NEEDS_RECURSIVE] = "a folder needs recursive",
      [ZX_COPY_INTO_ITSELF] = "cannot copy a folder into itself",
      [ZX_COPY_SAME_FILE] = "cannot copy a file to itself",
      [ZX_COPY_SPECIAL] = "only files, folders and links can be copied"};
  int recursive = io_follow(r, args, count, 2, call);
  char *from = io_string(r, args, count, 0, call);
  char *to = io_string(r, args, count, 1, call);
  int result = zx_process_copy(from, to, recursive);
  int error = errno;
  free(from);
  free(to);
  if (result == ZX_COPY_FAILED) {
    io_errno(r, call, error);
  }
  if (result != ZX_COPY_DONE) {
    io_fail(r, call, messages[result]);
  }
  return zx_void();
}

/* resolvePath(path) */
static ZxValue resolve_path(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  char *path = io_string(r, args, count, 0, "resolvePath");
  char *real = zx_process_resolve(path);
  int error = errno;
  free(path);
  if (!real) {
    io_errno(r, "resolvePath", error);
  }
  ZxValue result = zx_utf8(r, real);
  free(real);
  return result;
}

void zx_process_folders_register(ZxRuntime *r) {
  zx_register_native(r, "process.walkFolder", walk_folder);
  zx_register_native(r, "process.copyPath", copy_path);
  zx_register_native(r, "process.resolvePath", resolve_path);
}
