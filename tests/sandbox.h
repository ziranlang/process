#include "zx/numeric_views.h"
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/syscall.h>

static int sandbox_call(ZxRuntime *r, const char *op, int handle, int parent,
                        int access, const char *path, ZxValue data) {
  ZxValue keys[] = {zx_utf8(r, "file"),   zx_utf8(r, "handle"), zx_utf8(r, "parent"),
                    zx_utf8(r, "access"), zx_utf8(r, "path"),   zx_utf8(r, "data"),
                    zx_utf8(r, "fd")};
  ZxValue args[] = {zx_utf8(r, op),    zx_number(handle), zx_number(parent),
                    zx_number(access), zx_utf8(r, path),  data,
                    zx_number(handle)};
  ZxValue result =
      r->call_value_service(r, zx_utf8(r, "process"), zx_object(r, keys, args, 7));
  ZxValue value = zx_get(r, result, zx_utf8(r, "value"));
  if (value.type != ZX_NUMBER) {
    value = zx_get(r, zx_get(r, result, zx_utf8(r, "error")), zx_utf8(r, "errno"));
    assert(value.type == ZX_NUMBER && value.number < 0);
  }
  return (int)value.number;
}

static void check_sandbox(ZxRuntime *r, const char *root) {
  pid_t pid = fork();
  assert(pid >= 0);
  if (!pid) {
    assert(!chdir(root));
    assert(!mkdir("allowed", 0700));
    assert(!close(open("allowed/test", O_CREAT | O_EXCL, 0600)));
    int inherited = open("denied", O_CREAT | O_EXCL, 0600);
    assert(inherited >= 0);

    ZxValue none = zx_void();
    assert(sandbox_call(r, "sandbox:close", inherited, 0, 0, "", none) == -EBADF);
    assert(fcntl(inherited, F_GETFD) >= 0);
    assert(sandbox_call(r, "sandbox:create", 0, 0, 8192, "", none) == -EINVAL);
    char link[64];
    snprintf(link, sizeof link, "/proc/self/fd/%d", inherited);
    assert(sandbox_call(r, "sandbox:path", 0, 0, 0, link, none) == -ELOOP);
    int private_fd = dup(inherited);
    assert(private_fd >= 0 && !close(private_fd));
    int rules = sandbox_call(r, "sandbox:create", 0, 0, 8191, "", none);
    assert(rules > 0);
    assert(fcntl(private_fd, F_GETFD) == FD_CLOEXEC);
    assert(sandbox_call(r, "fd:close", private_fd, 0, 0, "", none) == -EBADF);
    int dir = sandbox_call(r, "sandbox:path", 0, 0, 0, "allowed", none);
    assert(dir > 0);
    assert(sandbox_call(r, "sandbox:add", rules, inherited, 4, "", none) == -EBADF);
    assert(sandbox_call(r, "sandbox:add", dir, rules, 4, "", none) == -EBADF);
    assert(!sandbox_call(r, "sandbox:add", rules, dir, 12, "", none));
    assert(!sandbox_call(r, "sandbox:close", dir, 0, 0, "", none));
    assert(sandbox_call(r, "sandbox:close", dir, 0, 0, "", none) == -EBADF);
    assert(!sandbox_call(r, "sandbox:no-new-privs", 0, 0, 0, "", none));
    assert(!sandbox_call(r, "sandbox:restrict", rules, 0, 0, "", none));
    assert(!sandbox_call(r, "sandbox:close", rules, 0, 0, "", none));
    assert(!close(open("allowed/test", O_RDONLY)));
    assert(open("denied", O_RDONLY) == -1 && errno == EACCES);
    assert(open("allowed/test", O_WRONLY) == -1 && errno == EACCES);
    assert(!close(inherited));
    struct sock_filter filter[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getppid, 0, 1),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
    assert(sandbox_call(r, "sandbox:filter", 0, 0, 0, "", zx_byte_string(r, "x", 1)) ==
           -EINVAL);
    static unsigned char oversized[(BPF_MAXINSNS + 1) * sizeof(struct sock_filter)];
    assert(sandbox_call(r, "sandbox:filter", 0, 0, 0, "",
                        zx_numeric_array(r, ZX_TA_U8, oversized, sizeof oversized)) ==
           -EINVAL);
    assert(syscall(SYS_getppid) > 0);
    assert(!sandbox_call(r, "sandbox:filter", 0, 0, 0, "",
                         zx_byte_string(r, (const char *)filter, sizeof filter)));
    assert(syscall(SYS_getppid) == -1 && errno == EPERM);
    _exit(0);
  }
  int status;
  assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status));
  pid = fork();
  assert(pid >= 0);
  if (!pid) {
    int baseline = fd_count();
    assert(sandbox_call(r, "sandbox:path", 0, 0, 0, root, zx_void()) > 0);
    assert(fd_count() == baseline + 1);
    struct stat user, net, after;
    assert(!stat("/proc/self/ns/user", &user) && !stat("/proc/self/ns/net", &net));
    int result = sandbox_call(r, "sandbox:unshare", 0, 0, 0, "", zx_void());
    fprintf(stderr, "sandbox:unshare returned %d\n", result);
    assert(!result || result == -EPERM);
    if (!result) {
      assert(!stat("/proc/self/ns/user", &after) && after.st_ino != user.st_ino);
      assert(!stat("/proc/self/ns/net", &after) && after.st_ino != net.st_ino);
    }
    zx_dispose(r);
    assert(fd_count() == baseline);
    _exit(0);
  }
  assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status));
  puts("PASS disposable renderer Landlock and seccomp denials, sandbox cleanup");
}
