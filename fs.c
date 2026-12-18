#include <math.h>
#include <stddef.h>
#include <ziran_value.h>

/* The node:fs and node:fs/promises functions that command-line programs use
   for files and directories. Each operation is one request to the
   process service. Failures become errors with Node's code, errno, syscall
   and path fields and its message. The promise functions run the same
   operations and settle with their result. */
static zx_value text(const char *value) {
  return zxv_string(value);
}

static int missing(zx_value value) {
  return zxv_equal(value, zxv_undefined()) || zxv_equal(value, zxv_null());
}

static int is_object(zx_value value) {
  return !zxv_equal(value, zxv_null()) && zxv_equal(zxv_typeof(value), text("object"));
}

static zx_value field(zx_value object, const char *name) {
  return is_object(object) ? zxv_get(object, text(name)) : zxv_undefined();
}

static zx_value argument(zx_value arguments, double index) {
  return zxv_get(arguments, zxv_number(index));
}

static zx_value join(zx_value left, const char *middle, zx_value right) {
  return zxv_concat(zxv_concat(left, text(middle)), right);
}

static const char *description(zx_value code) {
  static const char *const names[][2] = {
      {"EACCES", "permission denied"},
      {"EBADF", "bad file descriptor"},
      {"EBUSY", "resource busy or locked"},
      {"EEXIST", "file already exists"},
      {"EINVAL", "invalid argument"},
      {"EIO", "i/o error"},
      {"EISDIR", "illegal operation on a directory"},
      {"ELOOP", "too many symbolic links encountered"},
      {"EMFILE", "too many open files"},
      {"ENAMETOOLONG", "name too long"},
      {"ENFILE", "file table overflow"},
      {"ENOENT", "no such file or directory"},
      {"ENOMEM", "not enough memory"},
      {"ENOSPC", "no space left on device"},
      {"ENOTDIR", "not a directory"},
      {"ENOTEMPTY", "directory not empty"},
      {"EPERM", "operation not permitted"},
      {"EROFS", "read-only file system"},
      {"EXDEV", "cross-device link not permitted"}};
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (zxv_equal(code, text(names[i][0]))) {
      return names[i][1];
    }
  }
  return "unknown error";
}

/* ENOENT: no such file or directory, open '/missing' */
static zx_value failure(zx_value info) {
  zx_value code = field(info, "code"), call = field(info, "syscall");
  zx_value path = field(info, "path"), destination = field(info, "dest");
  if (zxv_equal(call, text("rm")) && zxv_equal(code, text("EISDIR"))) {
    zx_value error = zxv_error(join(
        text("Path is a directory: rm returned EISDIR (is a directory)"), " ", path));
    zxv_set(error, text("code"), text("ERR_FS_EISDIR"));
    zxv_set(error, text("errno"), zxv_number(21));
    zxv_set(error, text("syscall"), call);
    zxv_set(error, text("path"), path);
    return error;
  }
  zx_value message = join(join(code, ": ", text(description(code))), ", ", call);
  if (zxv_is_string(path)) {
    message = zxv_concat(join(message, " '", path), text("'"));
  }
  if (zxv_is_string(destination)) {
    message = zxv_concat(join(message, " -> '", destination), text("'"));
  }
  zx_value error = zxv_error(message);
  zxv_set(error, text("errno"), field(info, "errno"));
  zxv_set(error, text("code"), code);
  zxv_set(error, text("syscall"), call);
  if (zxv_is_string(path)) {
    zxv_set(error, text("path"), path);
  }
  if (zxv_is_string(destination)) {
    zxv_set(error, text("dest"), destination);
  }
  return error;
}

static zx_value request(zx_value fields) {
  zx_value reply = zxv_call1(zxv_value_service("process"), fields);
  if (!is_object(reply)) {
    zxv_throw(zxv_error(text("File access requires a command-line host")));
  }
  zx_value error = field(reply, "error");
  if (is_object(error)) {
    zxv_throw(failure(error));
  }
  return field(reply, "value");
}

static zx_value path_of(zx_value value, const char *name) {
  if (!zxv_is_string(value)) {
    zxv_throw(zxv_error(zxv_concat(join(text("The \""), name, text("\"")),
                                   text(" argument must be of type string"))));
  }
  return value;
}

/* An options argument is an encoding name or an object with that field. */
static zx_value option(zx_value options, const char *name) {
  if (zxv_is_string(options)) {
    return zxv_equal(text(name), text("encoding")) ? options : zxv_undefined();
  }
  return field(options, name);
}

static zx_value buffer_of(zx_value bytes) {
  return zxv_call1(zxv_import("ziran/bytes/buffer.c", "zx_buffer_wrap"), bytes);
}

static zx_value read_file(zx_value unused, zx_value arguments) {
  (void)unused;
  zx_value path = path_of(argument(arguments, 0), "path");
  zx_value encoding = option(argument(arguments, 1), "encoding");
  zx_value buffer = buffer_of(request(zxv_record("file", text("read"), "path", path)));
  return missing(encoding) ? buffer
                           : zxv_call1(zxv_get(buffer, text("toString")), encoding);
}

static zx_value write_with(zx_value arguments, const char *flags) {
  zx_value path = path_of(argument(arguments, 0), "path");
  zx_value data = argument(arguments, 1), options = argument(arguments, 2);
  if (zxv_is_string(data)) {
    data = zxv_call2(zxv_import("ziran/bytes/buffer.c", "zx_buffer_from"), data,
                     option(options, "encoding"));
  }
  zx_value flag = option(options, "flag"), mode = option(options, "mode");
  request(zxv_record("file", text("write"), "path", path, "data", data, "flags",
                     missing(flag) ? text(flags) : flag, "mode",
                     missing(mode) ? zxv_number(438) : mode));
  return zxv_undefined();
}

static zx_value write_file(zx_value unused, zx_value arguments) {
  (void)unused;
  return write_with(arguments, "w");
}

static zx_value append_file(zx_value unused, zx_value arguments) {
  (void)unused;
  return write_with(arguments, "a");
}

static zx_value rename_file(zx_value unused, zx_value arguments) {
  (void)unused;
  request(zxv_record("file", text("rename"), "path",
                     path_of(argument(arguments, 0), "oldPath"), "to",
                     path_of(argument(arguments, 1), "newPath")));
  return zxv_undefined();
}

static zx_value unlink_file(zx_value unused, zx_value arguments) {
  (void)unused;
  request(zxv_record("file", text("unlink"), "path",
                     path_of(argument(arguments, 0), "path")));
  return zxv_undefined();
}

static zx_value remove_path(zx_value unused, zx_value arguments) {
  (void)unused;
  zx_value options = argument(arguments, 1);
  request(zxv_record("file", text("rm"), "path",
                     path_of(argument(arguments, 0), "path"), "force",
                     zxv_boolean(zxv_truth(field(options, "force"))), "recursive",
                     zxv_boolean(zxv_truth(field(options, "recursive")))));
  return zxv_undefined();
}

/* The options are a mode or {recursive, mode}. A recursive call returns the
   first directory it created. */
static zx_value make_directory(zx_value unused, zx_value arguments) {
  (void)unused;
  zx_value options = argument(arguments, 1);
  zx_value mode = zxv_is_number(options) ? options : field(options, "mode");
  int recursive = zxv_truth(field(options, "recursive"));
  zx_value made = request(zxv_record(
      "file", text("mkdir"), "path", path_of(argument(arguments, 0), "path"), "mode",
      missing(mode) ? zxv_number(511) : mode, "recursive", zxv_boolean(recursive)));
  return recursive ? made : zxv_undefined();
}

static zx_value has_type(zx_value expected, zx_value arguments) {
  (void)arguments;
  double mode = zxv_as_number(zxv_get(expected, zxv_number(0)));
  double type = zxv_as_number(zxv_get(expected, zxv_number(1)));
  return zxv_boolean(fmod(floor(mode / 4096), 16) == type);
}

static zx_value decorate_stats(zx_value stats) {
  zx_value mode = field(stats, "mode");
  zxv_set(stats, text("isFile"), zxv_bind(has_type, zxv_list(mode, zxv_number(8))));
  zxv_set(stats, text("isDirectory"),
          zxv_bind(has_type, zxv_list(mode, zxv_number(4))));
  zxv_set(stats, text("isSymbolicLink"),
          zxv_bind(has_type, zxv_list(mode, zxv_number(10))));
  return stats;
}

static zx_value status(zx_value arguments, const char *operation) {
  return decorate_stats(request(zxv_record("file", text(operation), "path",
                                           path_of(argument(arguments, 0), "path"))));
}

static zx_value stat_path(zx_value unused, zx_value arguments) {
  (void)unused;
  return status(arguments, "stat");
}

static zx_value lstat_path(zx_value unused, zx_value arguments) {
  (void)unused;
  return status(arguments, "lstat");
}

static zx_value is_kind(zx_value pair, zx_value arguments) {
  (void)arguments;
  return zxv_boolean(
      zxv_equal(zxv_get(pair, zxv_number(0)), zxv_get(pair, zxv_number(1))));
}

/* Names in directory order, or entries with their type for withFileTypes. */
static zx_value read_directory(zx_value unused, zx_value arguments) {
  (void)unused;
  zx_value listing = request(zxv_record("file", text("readdir"), "path",
                                        path_of(argument(arguments, 0), "path")));
  zx_value names = field(listing, "names"), kinds = field(listing, "kinds");
  if (!zxv_truth(field(argument(arguments, 1), "withFileTypes"))) {
    return names;
  }
  zx_value entries = zxv_array();
  for (double i = 0; i < zxv_length(names); i++) {
    zx_value kind = zxv_get(kinds, zxv_number(i));
    zxv_method1(
        entries, "push",
        zxv_record("name", zxv_get(names, zxv_number(i)), "isFile",
                   zxv_bind(is_kind, zxv_list(kind, text("file"))), "isDirectory",
                   zxv_bind(is_kind, zxv_list(kind, text("directory"))),
                   "isSymbolicLink", zxv_bind(is_kind, zxv_list(kind, text("link")))));
  }
  return entries;
}

static zx_value change_mode(zx_value unused, zx_value arguments) {
  (void)unused;
  request(zxv_record("file", text("chmod"), "path",
                     path_of(argument(arguments, 0), "path"), "mode",
                     argument(arguments, 1)));
  return zxv_undefined();
}

static zx_value check_access(zx_value unused, zx_value arguments) {
  (void)unused;
  zx_value mode = argument(arguments, 1);
  request(zxv_record("file", text("access"), "path",
                     path_of(argument(arguments, 0), "path"), "mode",
                     missing(mode) ? zxv_number(0) : mode));
  return zxv_undefined();
}

static zx_value invoke(zx_value call, zx_value arguments) {
  (void)arguments;
  return zxv_call(zxv_get(call, zxv_number(0)), zxv_get(call, zxv_number(1)));
}

static zx_value exists(zx_value unused, zx_value arguments) {
  (void)unused;
  if (!zxv_is_string(argument(arguments, 0))) {
    return zxv_boolean(0);
  }
  zx_value outcome = zxv_protect(
      zxv_bind(invoke, zxv_list(zxv_bind(check_access, zxv_undefined()), arguments)));
  return zxv_boolean(zxv_truth(zxv_get(outcome, zxv_number(0))));
}

/* Run the operation now and settle a promise with its result or error. */
static zx_value promised(zx_value operation, zx_value arguments) {
  zx_value pending = zxv_promise_with_resolvers();
  zx_value outcome = zxv_protect(zxv_bind(invoke, zxv_list(operation, arguments)));
  zx_value settle =
      zxv_get(pending, zxv_truth(zxv_get(outcome, zxv_number(0))) ? text("resolve")
                                                                  : text("reject"));
  zxv_call1(settle, zxv_get(outcome, zxv_number(1)));
  return zxv_get(pending, text("promise"));
}

static zx_value later(zx_value operation) {
  return zxv_bind(promised, operation);
}

static zx_value file_constant(zx_value key, zx_value args) {
  (void)args;
  return zxv_get(request(zxv_record("file", text("constants"))), key);
}

static zx_value constants(void) {
  zx_value result = zxv_object();
  zxv_define_property(result, text("O_RDWR"),
                      zxv_record("get", zxv_bind(file_constant, text("O_RDWR")),
                                 "enumerable", zxv_boolean(1)));
  zxv_define_property(result, text("O_CREAT"),
                      zxv_record("get", zxv_bind(file_constant, text("O_CREAT")),
                                 "enumerable", zxv_boolean(1)));
  return result;
}

static zx_value stat_space(zx_value unused, zx_value args) {
  (void)unused;
  return request(
      zxv_record("file", text("statfs"), "path", path_of(argument(args, 0), "path")));
}

static zx_value open_file(zx_value unused, zx_value args) {
  (void)unused;
  zx_value flags = argument(args, 1);
  return request(zxv_record(
      "file", text("open"), "path", path_of(argument(args, 0), "path"), "flags",
      missing(flags) ? text("r") : flags, "mode", argument(args, 2)));
}

static zx_value descriptor_op(zx_value call, zx_value args) {
  return request(zxv_record("file", call, "fd", argument(args, 0)));
}

static double byte_index(zx_value value, double default_value, double limit) {
  if (missing(value)) {
    return default_value;
  }
  double index = zxv_as_number(value);
  if (!zxv_is_number(value) ||
      !(index >= 0 && index <= limit && floor(index) == index)) {
    zx_value error = zxv_range_error(text("Buffer offset or length is out of range"));
    zxv_set(error, text("code"), text("ERR_OUT_OF_RANGE"));
    zxv_throw(error);
  }
  return index;
}

static zx_value write_descriptor(zx_value unused, zx_value args) {
  (void)unused;
  zx_value data = argument(args, 1), position = argument(args, 4);
  double offset = 0, length;
  if (zxv_is_string(data)) {
    position = argument(args, 2);
    data = zxv_call2(zxv_import("ziran/bytes/buffer.c", "zx_buffer_from"), data,
                     argument(args, 3));
    length = zxv_length(data);
  } else {
    double size = zxv_length(data);
    offset = byte_index(argument(args, 2), 0, size);
    length = byte_index(argument(args, 3), size - offset, size - offset);
  }
  return request(zxv_record("file", text("fd:write"), "fd", argument(args, 0), "data",
                            data, "position", position, "offset", zxv_number(offset),
                            "length", zxv_number(length)));
}

static zx_value handle_fd(zx_value state, const char *call) {
  zx_value fd = field(state, "fd");
  if (zxv_as_number(fd) < 0) {
    zx_value error = zxv_error(text("file closed"));
    zxv_set(error, text("code"), text("EBADF"));
    zxv_set(error, text("syscall"), text(call));
    zxv_throw(error);
  }
  return fd;
}

static zx_value handle_stat(zx_value state, zx_value args) {
  (void)args;
  return decorate_stats(
      request(zxv_record("file", text("fd:fstat"), "fd", handle_fd(state, "fstat"))));
}

static zx_value handle_read(zx_value state, zx_value args) {
  zx_value fd = handle_fd(state, "read"), buffer = argument(args, 0);
  double size = zxv_length(buffer);
  double offset = byte_index(argument(args, 1), 0, size);
  double length = byte_index(argument(args, 2), size - offset, size - offset);
  zx_value bytes =
      request(zxv_record("file", text("fd:read"), "fd", fd, "length",
                         zxv_number(length), "position", argument(args, 3)));
  zxv_method2(buffer, "set", bytes, zxv_number(offset));
  return zxv_record("bytesRead", zxv_number(zxv_length(bytes)), "buffer", buffer);
}

static zx_value handle_close(zx_value state, zx_value args) {
  (void)args;
  zx_value fd = field(state, "fd");
  if (zxv_as_number(fd) >= 0) {
    zxv_set(state, text("fd"), zxv_number(-1));
    request(zxv_record("file", text("fd:close"), "fd", fd));
  }
  return zxv_undefined();
}

static zx_value handle_number(zx_value state, zx_value args) {
  (void)args;
  return field(state, "fd");
}

static zx_value open_handle(zx_value unused, zx_value args) {
  zx_value state = zxv_record("fd", open_file(unused, args));
  zx_value handle = zxv_record("read", later(zxv_bind(handle_read, state)), "stat",
                               later(zxv_bind(handle_stat, state)), "close",
                               later(zxv_bind(handle_close, state)));
  zxv_define_property(handle, text("fd"),
                      zxv_record("get", zxv_bind(handle_number, state)));
  return handle;
}

zx_value zx_fs_sync(void) {
  zx_value none = zxv_undefined();
  zx_value api = zxv_record(
      "readFileSync", zxv_bind(read_file, none), "writeFileSync",
      zxv_bind(write_file, none), "appendFileSync", zxv_bind(append_file, none),
      "renameSync", zxv_bind(rename_file, none), "unlinkSync",
      zxv_bind(unlink_file, none), "rmSync", zxv_bind(remove_path, none));
  zxv_set(api, text("constants"), constants());
  zxv_set(api, text("openSync"), zxv_bind(open_file, none));
  zxv_set(api, text("writeSync"), zxv_bind(write_descriptor, none));
  zxv_set(api, text("fsyncSync"), zxv_bind(descriptor_op, text("fd:fsync")));
  zxv_set(api, text("closeSync"), zxv_bind(descriptor_op, text("fd:close")));
  zxv_set(api, text("statfsSync"), zxv_bind(stat_space, none));
  zxv_set(api, text("mkdirSync"), zxv_bind(make_directory, none));
  zxv_set(api, text("statSync"), zxv_bind(stat_path, none));
  zxv_set(api, text("lstatSync"), zxv_bind(lstat_path, none));
  zxv_set(api, text("readdirSync"), zxv_bind(read_directory, none));
  zxv_set(api, text("chmodSync"), zxv_bind(change_mode, none));
  zxv_set(api, text("accessSync"), zxv_bind(check_access, none));
  zxv_set(api, text("existsSync"), zxv_bind(exists, none));
  return api;
}

zx_value zx_fs_promises(void) {
  zx_value none = zxv_undefined();
  zx_value api = zxv_record("readFile", later(zxv_bind(read_file, none)), "writeFile",
                            later(zxv_bind(write_file, none)), "appendFile",
                            later(zxv_bind(append_file, none)), "rename",
                            later(zxv_bind(rename_file, none)), "unlink",
                            later(zxv_bind(unlink_file, none)), "rm",
                            later(zxv_bind(remove_path, none)));
  zxv_set(api, text("open"), later(zxv_bind(open_handle, none)));
  zxv_set(api, text("mkdir"), later(zxv_bind(make_directory, none)));
  zxv_set(api, text("stat"), later(zxv_bind(stat_path, none)));
  zxv_set(api, text("lstat"), later(zxv_bind(lstat_path, none)));
  zxv_set(api, text("readdir"), later(zxv_bind(read_directory, none)));
  zxv_set(api, text("chmod"), later(zxv_bind(change_mode, none)));
  zxv_set(api, text("access"), later(zxv_bind(check_access, none)));
  return api;
}
