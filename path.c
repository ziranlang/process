#include "facts.h"
#include "relative.h"
#include <stdlib.h>

/* POSIX paths are strings, including non-ASCII text and repeated slashes.
   These operations never open a file or follow a symbolic link. */
static int path_length(zx_value path) {
  if (!zxv_is_string(path)) {
    zxv_throw(zxv_string("Expected a path string"));
  }
  return (int)zxv_length(path);
}

static zx_value part(zx_value path, int start, int end) {
  return zxv_method2(path, "slice", zxv_number(start), zxv_number(end));
}

static int tail(zx_value path) {
  int end = path_length(path);
  while (end > 0 && zxv_char_code(path, end - 1) == '/') {
    end--;
  }
  return end;
}

static int last_component(zx_value path, int end) {
  while (end > 0 && zxv_char_code(path, end - 1) != '/') {
    end--;
  }
  return end;
}

zx_value zx_path_basename(zx_value path) {
  int end = tail(path);
  return part(path, last_component(path, end), end);
}

zx_value zx_path_dirname(zx_value path) {
  int end = last_component(path, tail(path)) - 1;
  int absolute = zxv_length(path) && zxv_char_code(path, 0) == '/';
  if (end <= 0) {
    return absolute ? zxv_string("/") : zxv_string(".");
  }
  return part(path, 0, absolute && end == 1 ? 2 : end);
}

zx_value zx_path_extname(zx_value path) {
  int end = tail(path);
  int start = last_component(path, end);
  for (int i = end - 1; i > start; i--) {
    if (zxv_char_code(path, i) == '.') {
      if (i == start + 1 && i == end - 1 && zxv_char_code(path, start) == '.') {
        break;
      }
      return part(path, i, end);
    }
  }
  return zxv_string("");
}

static void append_parts(zx_value stack, zx_value path, int absolute) {
  int length = path_length(path);
  int start = 0;
  for (int end = 0; end <= length; end++) {
    if (end != length && zxv_char_code(path, end) != '/') {
      continue;
    }
    if (end > start) {
      zx_value name = part(path, start, end);
      if (zxv_equal(name, zxv_string(".."))) {
        int size = (int)zxv_length(stack);
        if (size && !zxv_equal(zxv_get(stack, zxv_number(size - 1)), name)) {
          zxv_method0(stack, "pop");
        } else if (!absolute) {
          zxv_method1(stack, "push", name);
        }
      } else if (!zxv_equal(name, zxv_string("."))) {
        zxv_method1(stack, "push", name);
      }
    }
    start = end + 1;
  }
}

/* join roots the result only at the first nonempty argument. A later
   leading slash is a separator, and a final slash survives normalization. */
static zx_value join_arguments(zx_value context, zx_value paths) {
  (void)context;
  zx_value stack = zxv_array(), slash = zxv_string("/");
  int seen = 0, absolute = 0, trailing = 0;
  for (int i = 0; i < zxv_length(paths); i++) {
    zx_value path = zxv_get(paths, zxv_number(i));
    int length = path_length(path);
    if (!length) {
      continue;
    }
    if (!seen) {
      absolute = zxv_char_code(path, 0) == '/';
      seen = 1;
    }
    trailing = zxv_char_code(path, length - 1) == '/';
    append_parts(stack, path, absolute);
  }
  if (absolute && !zxv_length(stack)) {
    return slash;
  }
  zx_value result =
      zxv_length(stack) ? zxv_method1(stack, "join", slash) : zxv_string(".");
  if (absolute) {
    result = zxv_concat(slash, result);
  }
  return trailing ? zxv_concat(result, slash) : result;
}

zx_value zx_path_joiner(void) {
  return zxv_bind(join_arguments, zxv_undefined());
}

/* Only consult the process when no absolute argument provides the root. */
static zx_value path_parts(zx_value paths) {
  int count = (int)zxv_length(paths);
  int first = count - 1;
  for (; first >= 0; first--) {
    zx_value path = zxv_get(paths, zxv_number(first));
    if (path_length(path) && zxv_char_code(path, 0) == '/') {
      break;
    }
  }
  zx_value stack = zxv_array();
  if (first < 0) {
    append_parts(stack, process_string_fact(zxv_string("cwd")), 1);
    first = 0;
  }
  for (int i = first; i < count; i++) {
    append_parts(stack, zxv_get(paths, zxv_number(i)), 1);
  }
  return stack;
}

static zx_value resolve_arguments(zx_value context, zx_value paths) {
  (void)context;
  zx_value slash = zxv_string("/");
  return zxv_concat(slash, zxv_method1(path_parts(paths), "join", slash));
}

zx_value zx_path_resolver(void) {
  return zxv_bind(resolve_arguments, zxv_undefined());
}

zx_value zx_path_relative(zx_value from, zx_value to) {
  zx_value left = path_parts(zxv_list(from));
  zx_value right = path_parts(zxv_list(to));
  int common = 0;
  while (common < zxv_length(left) && common < zxv_length(right) &&
         zxv_equal(zxv_get(left, zxv_number(common)),
                   zxv_get(right, zxv_number(common)))) {
    common++;
  }
  zx_value result = zxv_array();
  for (int i = common; i < zxv_length(left); i++) {
    zxv_method1(result, "push", zxv_string(".."));
  }
  for (int i = common; i < zxv_length(right); i++) {
    zxv_method1(result, "push", zxv_get(right, zxv_number(i)));
  }
  return zxv_method1(result, "join", zxv_string("/"));
}

zx_value zx_path_lexical(zx_value from, zx_value to) {
  if (!zxv_is_string(from) || !zxv_is_string(to) ||
      zxv_find(from, zxv_char(0), 0) >= 0 || zxv_find(to, zxv_char(0), 0) >= 0) {
    return zxv_throw(zxv_string("Expected POSIX path strings"));
  }
  unsigned char *base = (unsigned char *)zxv_utf8(from);
  unsigned char *target = (unsigned char *)zxv_utf8(to);
  if (!base || !target) {
    free(base);
    free(target);
    return zxv_throw(zxv_string("Cannot encode path"));
  }
  size_t a = strlen((const char *)base), b = strlen((const char *)target);
  size_t n = zx_path_relative_lexical(base, a, target, b, NULL, 0);
  unsigned char *out = n < UINT32_MAX ? malloc(n + 1) : NULL;
  if (out) {
    zx_path_relative_lexical(base, a, target, b, out, n);
  }
  free(base);
  free(target);
  if (!out) {
    return zxv_throw(zxv_string("Cannot construct lexical relative path"));
  }
  zx_value result = zxv_string_from_utf8(out, (unsigned)n);
  free(out);
  return result;
}
