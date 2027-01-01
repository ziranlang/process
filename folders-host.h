#ifndef ZIRAN_PROCESS_FOLDERS_HOST_H
#define ZIRAN_PROCESS_FOLDERS_HOST_H

/* Whole folders of a POSIX system: list them within limits, and copy them. Paths are
 * raw bytes. Define _GNU_SOURCE before the first system header. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { ZX_WALK_FILE, ZX_WALK_DIRECTORY, ZX_WALK_PROBLEM };

typedef struct {
  size_t max_depth, max_directories, max_entries;
  int follow;       /* Enter folders behind links, each only once. */
  int prune_hidden; /* Report hidden folders without entering them. */
} ZxProcessWalkOptions;

typedef struct {
  void *context;
  int (*cancelled)(void *context);
  /* `error` is the errno of a problem. Returns zero when there is no room left. */
  int (*report)(void *context, const char *path, size_t size, int kind, int error);
} ZxProcessWalkOutput;

enum { ZX_WALK_DONE, ZX_WALK_TRUNCATED, ZX_WALK_CANCELLED, ZX_WALK_FAILED };

enum {
  ZX_COPY_DONE,
  ZX_COPY_FAILED, /* See errno. */
  ZX_COPY_NEEDS_RECURSIVE,
  ZX_COPY_INTO_ITSELF,
  ZX_COPY_SAME_FILE,
  ZX_COPY_SPECIAL
};

/* A path that grows by names and is cut back again. */
typedef struct {
  char *text;
  size_t size, room;
} FolderPath;

static inline bool folder_path_add(FolderPath *path, const char *text) {
  size_t more = strlen(text);
  bool slash = path->size && path->text[path->size - 1] != '/' && *text != '/';
  size_t need = path->size + slash + more + 1;
  if (need > path->room) {
    size_t room = need * 2;
    char *grown = realloc(path->text, room);
    if (!grown) {
      return false;
    }
    path->text = grown;
    path->room = room;
  }
  if (slash) {
    path->text[path->size++] = '/';
  }
  memcpy(path->text + path->size, text, more + 1);
  path->size += more;
  return true;
}

static inline void folder_path_cut(FolderPath *path, size_t size) {
  path->size = size;
  path->text[size] = '\0';
}

/* FolderNames of a folder, each after one byte for its kind. */
typedef struct {
  char *bytes;
  size_t size, room;
  char **items;
  size_t count, item_room;
} FolderNames;

static inline void folder_names_free(FolderNames *names) {
  free(names->bytes);
  free(names->items);
}

static inline bool folder_names_add(FolderNames *names, unsigned char kind,
                                    const char *name) {
  size_t need = strlen(name) + 2;
  if (names->room - names->size < need) {
    size_t room = (names->room + need) * 2;
    char *grown = realloc(names->bytes, room);
    if (!grown) {
      return false;
    }
    names->bytes = grown;
    names->room = room;
  }
  names->bytes[names->size] = (char)kind;
  memcpy(names->bytes + names->size + 1, name, need - 1);
  names->size += need;
  names->count++;
  return true;
}

static inline int folder_by_name(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The bytes no longer move, so the names can be pointed at. */
static inline bool folder_names_index(FolderNames *names) {
  names->items = malloc((names->count + 1) * sizeof *names->items);
  if (!names->items) {
    return false;
  }
  char *at = names->bytes;
  for (size_t i = 0; i < names->count; i++) {
    names->items[i] = at + 1;
    at += strlen(at + 1) + 2;
  }
  return true;
}

static inline unsigned char folder_kind_of(mode_t mode) {
  return S_ISDIR(mode)   ? DT_DIR
         : S_ISREG(mode) ? DT_REG
         : S_ISLNK(mode) ? DT_LNK
                         : DT_UNKNOWN;
}

enum { FOLDER_NAMES_READ, FOLDER_NAMES_FAILED, FOLDER_NAMES_CANCELLED };

/* With `out`, this lists for a walk: it can be cancelled and leaves out broken links.
 */
static inline int folder_names_read(const char *folder, const ZxProcessWalkOutput *out,
                                    FolderNames *names) {
  *names = (FolderNames){0};
  DIR *stream = opendir(folder);
  if (!stream) {
    return FOLDER_NAMES_FAILED;
  }
  int status = FOLDER_NAMES_READ;
  for (;;) {
    errno = 0;
    struct dirent *entry = readdir(stream);
    if (!entry) {
      if (errno) {
        status = FOLDER_NAMES_FAILED;
      }
      break;
    }
    const char *name = entry->d_name;
    if (!strcmp(name, ".") || !strcmp(name, "..")) {
      continue;
    }
    if (out && out->cancelled(out->context)) {
      status = FOLDER_NAMES_CANCELLED;
      break;
    }
    unsigned char kind = entry->d_type;
    struct stat info;
    if (kind == DT_UNKNOWN) {
      if (fstatat(dirfd(stream), name, &info, AT_SYMLINK_NOFOLLOW)) {
        if (out) {
          continue;
        }
        status = FOLDER_NAMES_FAILED;
        break;
      }
      kind = folder_kind_of(info.st_mode);
    }
    if (out && kind == DT_LNK && fstatat(dirfd(stream), name, &info, 0)) {
      continue;
    }
    if (!folder_names_add(names, kind, name)) {
      status = FOLDER_NAMES_FAILED;
      break;
    }
  }
  if (status == FOLDER_NAMES_READ && !folder_names_index(names)) {
    status = FOLDER_NAMES_FAILED;
  }
  int error = errno;
  closedir(stream);
  if (status != FOLDER_NAMES_READ) {
    folder_names_free(names);
  }
  errno = error;
  return status;
}

typedef struct FolderNext {
  struct FolderNext *next;
  size_t depth;
  char path[];
} FolderNext;

typedef struct {
  const ZxProcessWalkOptions *options;
  const ZxProcessWalkOutput *out;
  FolderNext *first, **last;
  /* Resolved folders behind links, by hash. Zero or a power of two places. */
  char **seen;
  size_t seen_count, seen_room;
  size_t directories, entries;
  bool truncated;
} FolderWalk;

static inline size_t folder_hash(const char *text) {
  uint64_t value = 14695981039346656037u;
  for (; *text; text++) {
    value = (value ^ (unsigned char)*text) * 1099511628211u;
  }
  return (size_t)(value ^ value >> 32);
}

static inline char **folder_seen_place(char **seen, size_t room, const char *path) {
  size_t at = folder_hash(path) & (room - 1);
  while (seen[at] && strcmp(seen[at], path)) {
    at = (at + 1) & (room - 1);
  }
  return seen + at;
}

enum {
  FOLDER_VISIT_NEW,
  FOLDER_VISIT_KNOWN,
  FOLDER_VISIT_UNRESOLVED,
  FOLDER_VISIT_FAILED
};

static inline int folder_visit(FolderWalk *walk, const char *path) {
  if (!walk->options->follow) {
    return FOLDER_VISIT_NEW;
  }
  char *real = realpath(path, NULL);
  if (!real) {
    return errno == ENOMEM ? FOLDER_VISIT_FAILED : FOLDER_VISIT_UNRESOLVED;
  }
  if (walk->seen_count * 2 >= walk->seen_room) {
    size_t room = walk->seen_room ? walk->seen_room * 2 : 64;
    char **seen = calloc(room, sizeof *seen);
    if (!seen) {
      free(real);
      return FOLDER_VISIT_FAILED;
    }
    for (size_t i = 0; i < walk->seen_room; i++) {
      if (walk->seen[i]) {
        *folder_seen_place(seen, room, walk->seen[i]) = walk->seen[i];
      }
    }
    free(walk->seen);
    walk->seen = seen;
    walk->seen_room = room;
  }
  char **place = folder_seen_place(walk->seen, walk->seen_room, real);
  if (*place) {
    free(real);
    return FOLDER_VISIT_KNOWN;
  }
  *place = real;
  walk->seen_count++;
  return FOLDER_VISIT_NEW;
}

static inline bool folder_enqueue(FolderWalk *walk, const char *path, size_t depth) {
  size_t size = strlen(path) + 1;
  FolderNext *folder = malloc(sizeof *folder + size);
  if (!folder) {
    return false;
  }
  folder->next = NULL;
  folder->depth = depth;
  memcpy(folder->path, path, size);
  *walk->last = folder;
  walk->last = &folder->next;
  return true;
}

static inline bool folder_report(FolderWalk *walk, const char *path, size_t size,
                                 int kind, int error) {
  if (walk->out->report(walk->out->context, path, size, kind, error)) {
    return true;
  }
  walk->truncated = true;
  return false;
}

/* What a path leads to. `link` says whether it is a link itself. */
static inline int folder_look(const char *path, struct stat *info, bool *link) {
  if (lstat(path, info)) {
    return -1;
  }
  *link = S_ISLNK(info->st_mode);
  return *link ? stat(path, info) : 0;
}

/* Returns ZX_WALK_DONE to go on with the next name. */
static inline int folder_walk_name(FolderWalk *walk, FolderPath *path, const char *name,
                                   size_t depth) {
  const ZxProcessWalkOptions *options = walk->options;
  if (walk->out->cancelled(walk->out->context)) {
    return ZX_WALK_CANCELLED;
  }
  if (walk->entries == options->max_entries) {
    walk->truncated = true;
    return ZX_WALK_TRUNCATED;
  }
  walk->entries++;
  if (!folder_path_add(path, name)) {
    return ZX_WALK_FAILED;
  }
  struct stat info;
  bool link;
  if (folder_look(path->text, &info, &link)) {
    return folder_report(walk, path->text, path->size, ZX_WALK_PROBLEM, errno)
               ? ZX_WALK_DONE
               : ZX_WALK_TRUNCATED;
  }
  bool folder = S_ISDIR(info.st_mode);
  if ((link && !(options->follow && folder)) || !(folder || S_ISREG(info.st_mode))) {
    return ZX_WALK_DONE;
  }
  if (!folder_report(walk, path->text, path->size,
                     folder ? ZX_WALK_DIRECTORY : ZX_WALK_FILE, 0)) {
    return ZX_WALK_TRUNCATED;
  }
  if (!folder || depth >= options->max_depth ||
      (options->prune_hidden && *name == '.')) {
    return ZX_WALK_DONE;
  }
  switch (folder_visit(walk, path->text)) {
  case FOLDER_VISIT_KNOWN:
    return ZX_WALK_DONE;
  case FOLDER_VISIT_FAILED:
    return ZX_WALK_FAILED;
  case FOLDER_VISIT_UNRESOLVED:
    return folder_report(walk, path->text, path->size, ZX_WALK_PROBLEM, errno)
               ? ZX_WALK_DONE
               : ZX_WALK_TRUNCATED;
  }
  if (walk->directories == options->max_directories) {
    walk->truncated = true;
    return ZX_WALK_DONE;
  }
  walk->directories++;
  return folder_enqueue(walk, path->text, depth + 1) ? ZX_WALK_DONE : ZX_WALK_FAILED;
}

static inline int folder_walk_one(FolderWalk *walk, FolderPath *path,
                                  const FolderNext *folder) {
  if (path->text) {
    folder_path_cut(path, 0);
  }
  if (!folder_path_add(path, folder->path)) {
    return ZX_WALK_FAILED;
  }
  FolderNames names;
  if (walk->out->cancelled(walk->out->context)) {
    return ZX_WALK_CANCELLED;
  }
  int status = folder_names_read(path->text, walk->out, &names);
  if (status == FOLDER_NAMES_CANCELLED) {
    return ZX_WALK_CANCELLED;
  }
  if (status == FOLDER_NAMES_FAILED) {
    if (errno == ENOMEM) {
      return ZX_WALK_FAILED;
    }
    return folder_report(walk, path->text, path->size, ZX_WALK_PROBLEM, errno)
               ? ZX_WALK_DONE
               : ZX_WALK_TRUNCATED;
  }
  qsort(names.items, names.count, sizeof *names.items, folder_by_name);
  int result = ZX_WALK_DONE;
  size_t base = path->size;
  for (size_t i = 0; i < names.count && result == ZX_WALK_DONE; i++) {
    result = folder_walk_name(walk, path, names.items[i], folder->depth);
    folder_path_cut(path, base);
  }
  int error = errno;
  folder_names_free(&names);
  errno = error;
  return result;
}

/* Reports what is below `root`, a level at a time and by name within a folder. Skips
 * links to files, broken links and special files. Unreadable parts are reported as
 * problems; only an unusable root fails, with errno. */
static inline int zx_process_walk(const char *root, const ZxProcessWalkOptions *options,
                                  const ZxProcessWalkOutput *out) {
  if (out->cancelled(out->context)) {
    return ZX_WALK_CANCELLED;
  }
  struct stat info;
  bool link;
  if (folder_look(root, &info, &link)) {
    return ZX_WALK_FAILED;
  }
  if (!S_ISDIR(info.st_mode) || (link && !options->follow)) {
    return ZX_WALK_DONE;
  }
  FolderWalk walk = {.options = options, .out = out, .directories = 1};
  walk.last = &walk.first;
  FolderPath path = {0};
  int result =
      folder_visit(&walk, root) == FOLDER_VISIT_NEW && folder_enqueue(&walk, root, 0)
          ? ZX_WALK_DONE
          : ZX_WALK_FAILED;
  int error = errno;
  while (walk.first) {
    FolderNext *folder = walk.first;
    if (result == ZX_WALK_DONE) {
      result = folder_walk_one(&walk, &path, folder);
      error = errno;
    }
    walk.first = folder->next;
    if (!walk.first) {
      walk.last = &walk.first;
    }
    free(folder);
  }
  for (size_t i = 0; i < walk.seen_room; i++) {
    free(walk.seen[i]);
  }
  free(walk.seen);
  free(path.text);
  errno = error;
  return result == ZX_WALK_DONE && walk.truncated ? ZX_WALK_TRUNCATED : result;
}

/* Where a path leads, if only its first parts exist: those resolved, then the rest as
 * it is. Free the result. NULL with errno on failure. */
static inline char *zx_process_resolve(const char *path) {
  size_t size = strlen(path) + 1;
  char *start = malloc(size);
  if (!start) {
    return NULL;
  }
  memcpy(start, path, size);
  /* `start` shrinks to the part that exists; `rest` is what follows it in `path`. */
  size_t rest = size - 1;
  struct stat info;
  while (stat(start, &info)) {
    size_t end = strlen(start);
    for (;;) {
      while (end > 1 && start[end - 1] == '/') {
        end--;
      }
      if (end > 2 && start[end - 1] == '.' && start[end - 2] == '/') {
        end--;
      } else {
        break;
      }
    }
    size_t name = end;
    while (name && start[name - 1] != '/') {
      name--;
    }
    if (end == name || (end - name == 2 && !memcmp(start + name, "..", 2))) {
      break;
    }
    rest = name;
    if (!name) {
      memcpy(start, ".", 2);
      continue;
    }
    size_t parent = name;
    while (parent > 1 && start[parent - 1] == '/') {
      parent--;
    }
    start[parent] = '\0';
  }
  char *real = realpath(start, NULL);
  int error = errno;
  free(start);
  FolderPath result = {.text = real,
                       .size = real ? strlen(real) : 0,
                       .room = real ? strlen(real) + 1 : 0};
  for (const char *at = path + rest; real && *at;) {
    size_t length = strcspn(at, "/");
    if (length && !(length == 1 && *at == '.')) {
      char *name = strndup(at, length);
      bool added = name && folder_path_add(&result, name);
      free(name);
      if (!added) {
        free(result.text);
        errno = ENOMEM;
        return NULL;
      }
    }
    at += length;
    at += strspn(at, "/");
  }
  errno = error;
  return result.text;
}

static inline int folder_open_file(const char *path, int flags, mode_t mode) {
  int fd;
  do {
    fd = open(path, flags | O_CLOEXEC, mode);
  } while (fd < 0 && errno == EINTR);
  return fd;
}

static inline bool folder_copy_bytes(int in, int out) {
  /* The kernel copies on its own, or shares the blocks, where the file systems allow
   * it. */
  ssize_t count;
#if defined(__linux__) && !defined(__ANDROID__)
  do {
    count = copy_file_range(in, NULL, out, NULL, 1 << 30, 0);
  } while (count > 0 || (count < 0 && errno == EINTR));
  if (count < 0 && errno != EXDEV && errno != ENOSYS && errno != EINVAL &&
      errno != EPERM && errno != EOPNOTSUPP && errno != EBADF) {
    return false;
  }
  /* It also reports the end for files in /proc, whose size is zero. */
#endif
  char buffer[1 << 14];
  for (;;) {
    count = read(in, buffer, sizeof buffer);
    if (count == 0) {
      return true;
    }
    if (count < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    for (char *at = buffer; count;) {
      ssize_t written = write(out, at, (size_t)count);
      if (written < 0 && errno == EINTR) {
        continue;
      }
      if (written <= 0) {
        if (!written) {
          errno = EIO;
        }
        return false;
      }
      at += written;
      count -= written;
    }
  }
}

static inline int folder_copy_file(const char *from, const char *to) {
  int in = folder_open_file(from, O_RDONLY, 0);
  if (in < 0) {
    return ZX_COPY_FAILED;
  }
  int result = ZX_COPY_FAILED;
  int out = -1;
  struct stat source, target;
  if (fstat(in, &source)) {
    goto done;
  }
  if (!S_ISREG(source.st_mode)) {
    result = ZX_COPY_SPECIAL;
    goto done;
  }
  out = folder_open_file(to, O_WRONLY | O_CREAT, source.st_mode & 07777);
  if (out < 0 || fstat(out, &target)) {
    goto done;
  }
  if (source.st_dev == target.st_dev && source.st_ino == target.st_ino) {
    result = ZX_COPY_SAME_FILE;
    goto done;
  }
  /* Only now is it certain that this does not empty the source. */
  if (S_ISREG(target.st_mode) &&
      (ftruncate(out, 0) || fchmod(out, source.st_mode & 07777))) {
    goto done;
  }
  if (folder_copy_bytes(in, out)) {
    result = ZX_COPY_DONE;
  }
done:;
  int error = errno;
  close(in);
  if (out >= 0) {
    close(out);
  }
  errno = error;
  return result;
}

static inline int folder_copy_link(const char *from, const char *to) {
  char target[PATH_MAX + 1];
  ssize_t size = readlink(from, target, PATH_MAX);
  if (size < 0) {
    return ZX_COPY_FAILED;
  }
  target[size] = '\0';
  return symlink(target, to) ? ZX_COPY_FAILED : ZX_COPY_DONE;
}

static inline bool folder_is(const char *path) {
  struct stat info;
  return !stat(path, &info) && S_ISDIR(info.st_mode);
}

/* Creates a folder and those above it that are missing. `path` is changed meanwhile. */
static inline bool folder_make(char *path) {
  if (!mkdir(path, 0777)) {
    return true;
  }
  int error = errno;
  size_t end = strlen(path);
  while (end && path[end - 1] != '/') {
    end--;
  }
  while (end > 1 && path[end - 1] == '/') {
    end--;
  }
  if (error == ENOENT && end) {
    char cut = path[end];
    path[end] = '\0';
    bool made = folder_make(path);
    path[end] = cut;
    if (!made) {
      return false;
    }
    if (!mkdir(path, 0777)) {
      return true;
    }
    error = errno;
  }
  if (folder_is(path)) {
    return true;
  }
  errno = error;
  return false;
}

static inline int folder_copy_all(FolderPath *from, FolderPath *to) {
  if (!folder_make(to->text)) {
    return ZX_COPY_FAILED;
  }
  FolderNames names;
  /* Read to the end first, so that no folder stays open while deeper ones are copied.
   */
  if (folder_names_read(from->text, NULL, &names) != FOLDER_NAMES_READ) {
    return ZX_COPY_FAILED;
  }
  int result = ZX_COPY_DONE;
  size_t from_size = from->size, to_size = to->size;
  for (size_t i = 0; i < names.count && result == ZX_COPY_DONE; i++) {
    const char *name = names.items[i];
    if (!folder_path_add(from, name) || !folder_path_add(to, name)) {
      result = ZX_COPY_FAILED;
    } else {
      switch ((unsigned char)name[-1]) {
      case DT_DIR:
        result = folder_copy_all(from, to);
        break;
      case DT_REG:
        result = folder_copy_file(from->text, to->text);
        break;
      case DT_LNK:
        result = folder_copy_link(from->text, to->text);
        break;
      }
    }
    folder_path_cut(from, from_size);
    folder_path_cut(to, to_size);
  }
  int error = errno;
  folder_names_free(&names);
  errno = error;
  return result;
}

static inline int folder_copy_tree(const char *from, const char *to) {
  char *source = realpath(from, NULL);
  char *target = source ? zx_process_resolve(to) : NULL;
  int result = ZX_COPY_FAILED;
  FolderPath in = {0}, out = {0};
  if (target) {
    size_t size = strlen(source);
    bool inside = !strncmp(source, target, size) &&
                  (size == 1 || !target[size] || target[size] == '/');
    if (inside) {
      result = ZX_COPY_INTO_ITSELF;
    } else if (folder_path_add(&in, from) && folder_path_add(&out, to)) {
      result = folder_copy_all(&in, &out);
    }
  }
  int error = errno;
  free(source);
  free(target);
  free(in.text);
  free(out.text);
  errno = error;
  return result;
}

/* Copies a file with its permissions, a link as a link, or a folder with both. Folders
 * are merged into existing ones and special files in them left out. */
static inline int zx_process_copy(const char *from, const char *to, int recursive) {
  struct stat info;
  if (lstat(from, &info)) {
    return ZX_COPY_FAILED;
  }
  switch (folder_kind_of(info.st_mode)) {
  case DT_DIR:
    return recursive ? folder_copy_tree(from, to) : ZX_COPY_NEEDS_RECURSIVE;
  case DT_LNK:
    return folder_copy_link(from, to);
  case DT_REG:
    return folder_copy_file(from, to);
  }
  return ZX_COPY_SPECIAL;
}

#endif
