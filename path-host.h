#ifndef ZIRAN_PROCESS_PATH_HOST_H
#define ZIRAN_PROCESS_PATH_HOST_H

/* Path operations for the process value service. Preserve the OS error and
 * both names on link failures. A link target need not exist. */
static ZxValue file_path_operation(ZxRuntime *r, ZxValue request, const char *op,
                                   const char *path) {
  int result;
  if (!strcmp(op, "link") || !strcmp(op, "symlink")) {
    char *to = file_text(r, request, "to");
    if (!to) {
      return file_error(r, EINVAL, op, path, NULL);
    }
    result = !strcmp(op, "link") ? link(path, to) : symlink(path, to);
    ZxValue reply = result ? file_error(r, errno, op, path, to) : file_done(r);
    free(to);
    return reply;
  }
  if (!strcmp(op, "readlink")) {
    size_t size = 128;
    for (;;) {
      char *target = malloc(size);
      if (!target) {
        return file_error(r, ENOMEM, op, path, NULL);
      }
      ssize_t n = readlink(path, target, size);
      if (n < 0 || (size_t)n < size) {
        ZxValue reply =
            n < 0 ? file_error(r, errno, op, path, NULL)
                  : file_reply(r, "value", zx_utf8_bytes(r, target, (size_t)n));
        free(target);
        return reply;
      }
      free(target);
      if (size > SIZE_MAX / 2) {
        return file_error(r, ENAMETOOLONG, op, path, NULL);
      }
      size *= 2;
    }
  }
  if (!strcmp(op, "remove")) {
    result = remove(path);
  } else if (!strcmp(op, "chdir")) {
    result = chdir(path);
  } else if (!strcmp(op, "truncate")) {
    double length = file_number(r, request, "length", -1);
    if (!(length >= 0 && length <= 9007199254740991.0 && length == floor(length))) {
      return file_error(r, EINVAL, op, path, NULL);
    }
    result = truncate(path, (off_t)length);
  } else if (!strcmp(op, "chown") || !strcmp(op, "lchown")) {
    double uid = file_number(r, request, "uid", -1),
           gid = file_number(r, request, "gid", -1);
    if (!(uid >= -1 && uid <= UINT_MAX && uid == floor(uid) && gid >= -1 &&
          gid <= UINT_MAX && gid == floor(gid))) {
      return file_error(r, EINVAL, op, path, NULL);
    }
    uid_t owner = (uid_t)(int64_t)uid;
    gid_t group = (gid_t)(int64_t)gid;
    result = op[0] == 'l' ? lchown(path, owner, group) : chown(path, owner, group);
  } else if (!strcmp(op, "utimens")) {
    struct timespec times[2];
    for (int i = 0; i < 2; i++) {
      double sec = file_number(r, request, i ? "mtime" : "atime", 0);
      double ns = file_number(r, request, i ? "mtimeNs" : "atimeNs", -1);
      if (!(fabs(sec) <= 9007199254740991.0 && sec == floor(sec) && ns >= -1 &&
            ns < 1e9 && ns == floor(ns))) {
        return file_error(r, EINVAL, op, path, NULL);
      }
      times[i].tv_sec = (time_t)sec;
      times[i].tv_nsec = ns == -1 ? UTIME_OMIT : (long)ns;
    }
    result = utimensat(AT_FDCWD, path, times, 0);
  } else {
    return file_error(r, EINVAL, op, path, NULL);
  }
  return result ? file_error(r, errno, op, path, NULL) : file_done(r);
}
#endif
