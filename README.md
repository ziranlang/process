# process

`inspection.c` reports the running target with `platform()`. It returns `linux`,
`android`, `win32`, `darwin`, `ios`, `web` or `unknown`. The executing host
supplies the value even when the image was built elsewhere.

The POSIX provider shares its existing `uname` lookup in `hostname-host.h`
with native consumers. `zx_process_hostname` borrows the node name from the
caller’s `struct utsname` and returns null on failure. Keeping the raw bytes
here lets each caller choose its encoding. Web and Windows use their own providers.

For a separate blocking lookup, include `canonical-host.h` with POSIX.1-2008
interfaces enabled. `zx_process_canonical_names` passes each canonical name
from `getaddrinfo` to a visitor until it returns nonzero. Copy names before
returning from the visitor. The function returns the resolver status and frees
the result list. Reading the kernel node name never triggers a lookup.

`executable-host.h` shares the regular-file and execute-access checks used by
`executable()` with native POSIX callers. `zx_process_find_executables` visits
matches in search order, preserving duplicate and empty PATH entries. Supply a
working directory for explicit paths and a home directory to expand `~` entries.
Relative PATH entries use the process working directory. This operation does
not execute programs or establish trust in a path.

`realpath-host.h` exposes the file service’s POSIX `zx_process_realpath` lookup.
It preserves native path bytes, follows symbolic links and requires an existing
path. Free the returned string or read `errno` on failure.

`home-host.h` extracts the same provider’s reentrant account lookup. Native
callers can read the home directory with `zx_process_account_home` or get a
complete `struct passwd` with `zx_process_account`. Both reuse the provider’s
`getpwuid_r` loop so multiple fields need only one system lookup. Free the
returned storage after reading the fields. Account records stay on the host.
The ZX service still honors `HOME` first and uses the effective user ID.

The `command` entry provides `argv()`, `env(name)` and `finish({status, output})`
for command-line programs on Linux, Android and the web. Call `finish` as
the final action. On native hosts it prints the output and exits with the
given status. In a browser, the page path is `argv()[0]` and repeated `arg`
query parameters supply the remaining words. The embedding page can set
`window.ziranCommandEnvironment` before startup. The command prints to the
console and displays its output in a `pre` element with a `data-ziran-exit`
status. Web commands with an Emscripten host run in a working directory
backed by IndexedDB, scoped by origin and page path. Use relative paths for
persistent files and serve the page over HTTPS or localhost for Web Locks.
The full `process` entry requires an operating system process host for
child processes and terminal input. In a browser its `argv()` is the page
path followed by the `arg` query parameters, relative paths start in the
folder of the bundled files, and `spawn` returns `-1`.

## POSIX paths and host information

The `path` entry provides `join(...paths)`, `resolve(...paths)`, `relative(from, to)`,
`basename(path)`, `dirname(path)` and `extname(path)`. The `os` entry provides
`homedir()` and `hostname()`. Projects can map `node:path` to `ziran/process/path`
and `node:os` to `ziran/process/os` for these named imports. The entries implement
this subset of the POSIX API. Path operations are lexical and never open files.

`join` keeps relative paths relative and preserves a final slash. `resolve` and
`relative` use the operating system working directory on Linux and Android.
The browser host uses the command's mounted directory during execution, the
page hostname and the embedding environment's `HOME`. A missing host value
raises an error when requested. Absolute paths resolve without a working directory.

`relativeLexical(from, to)` compares absolute POSIX paths without consulting the
working directory. It ignores redundant slashes and `.` but preserves `..` in the
target. For example, `/a/b` to `/a/link/../x` yields `../link/../x`. Equal paths
yield an empty string. It throws for relative inputs or when the first divergent
base component is `..` and the target still has a component. Use this for display,
never for access checks. Native callers can pass raw bytes to `relative.h`.

The existing `relative` resolver normalizes parents before comparison. The
lexical variant follows the absolute POSIX cases of pathdiff 0.2.3 (MIT or
Apache-2.0). GLib 2.84.0 [GLocalFile](https://github.com/GNOME/glib/blob/2.84.0/gio/glocalfile.c)
(LGPL-2.1-or-later) canonicalizes inputs. A C99 cursor keeps raw names, needs
constant scratch space and adds no system dependency. No upstream code was copied.

## Process and console objects

The `node` entry exports `process`, `console` and the `NodeJS.ErrnoException`
type for programs that use them without importing them. Map the three names to
`ziran/process/node` in the project's `[globals]` table.

`process.argv` holds the executable, the absolute program path and the program
arguments. `process.env` is the environment at startup, and `execPath` and
`pid` describe the running process where the host has them. Assign an integer
to `process.exitCode` and the command-line runner exits with it after pending
work has finished. `process.exit(code)` ends the program at once and requires
a command-line host. `process.stdout.write(text)` and `process.stderr.write(text)`
write UTF-8 without a newline.

`console.log`, `info` and `debug` write a line to standard output, and `warn`
and `error` write to standard error. Arguments are separated by spaces. Strings
print as they are, errors print their stack and other objects print as JSON
text. Signal handlers, standard input and the remaining `process` members are
outside this subset.

## Files and directories

The `fs-promises` and `fs` entries provide a subset of Node's file API
on a command-line host. Map `node:fs/promises` to
`ziran/process/fs-promises` and `node:fs` to `ziran/process/fs`.

`readFile` returns a buffer, or text when given an encoding. `writeFile` and
`appendFile` take text or bytes with optional `encoding`, `mode` and `flag`
(`w`, `wx`, `a` or `ax`). `mkdir` accepts a mode or `{recursive, mode}` and a
recursive call returns the first directory it created. `rm` accepts `force` and
`recursive`. `rename`, `unlink`, `chmod`, `access`, `stat`, `lstat` and
`readdir` support file and directory operations. Set `withFileTypes` for typed
directory entries. The `fs` entry has the same operations with a `Sync`
suffix and `existsSync`.

`open` returns a `FileHandle` with `fd`, `stat()`, `read(buffer, offset,
length, position)` and `close()`. Close each handle explicitly. A positioned
read leaves the current file offset unchanged. The `fs` entry exposes
`openSync`, `writeSync`, `fsyncSync`, `closeSync` and `statfsSync`. Writes take
text or a byte array and return the number of bytes written. `openSync` and
`open` accept string modes such as `r`, `w`, `wx` and `a+` or numeric flags.
`constants.O_RDWR` and `constants.O_CREAT` come from the command host.

The process file service returns `atimeSec` and `atimeNs`, `mtimeSec` and
`mtimeNs`, `ctimeSec` and `ctimeNs` alongside the millisecond fields for
`stat`, `lstat` and `fd:fstat`. Each pair gives whole seconds and a nanosecond
fraction. The `rmdir` request removes an empty directory only. A regular file
or symlink remains in place and returns `ENOTDIR`.

On little-endian Linux, `fd:getdents64` reads up to 16 KiB of native directory
records from an open directory. It preserves filename bytes and advances the
open descriptor. `fd:dirseek` takes `whence` and the two unsigned words `lo`
and `hi` of a signed offset. The response is `[lo, hi]`, preserving a directory
cookie even when it exceeds the integer precision of a JavaScript number.

A failure is an error with Node's `code`, `errno`, `syscall`, `path` and
message, such as `ENOENT: no such file or directory, open '/missing'`. The
promise functions perform the operation when called and settle with its
result. Streams, watchers, links and `Date` fields of `stat` are outside this
subset. A browser host rejects file requests.

## Cancellable callbacks

Import `schedule` from `ziran/process/schedule`. `schedule(callback, ms)` returns a
function that cancels the queued callback. A zero delay runs on the next turn.
Delays range from 0 through 2147483647 milliseconds. The runner uses ZX delays
and needs no window. Calling the cancellation function again is safe.

## Promise timers

Map `node:timers/promises` to `ziran/process/timers-promises` for
`setTimeout(delay?, value?)`. The promise fulfills after the requested delay in
milliseconds. A missing delay, a value below 1 or above 2147483647, or `NaN`
uses 1 ms. Fractional delays are truncated. Timers run independently and keep
headless commands alive. This entry supports the delay and value arguments only.

## Request-local data

Map `node:async_hooks` to `ziran/process/async-hooks` for `AsyncLocalStorage<T>`.
`run(store, callback, ...args)` returns the callback result and restores the
calling scope immediately, including when the callback throws or returns a
promise. `getStore()` returns the current store or `undefined`. Each instance
has its own key. Tasks, promise handlers, microtasks and timers retain the
bindings in effect when scheduled. Other Node hooks are outside this entry.

## Callback functions and data comparison

The `util` entry provides `promisify(fn)` and `isDeepStrictEqual(a, b)`.
Projects can map `node:util` to `ziran/process/util` for these two names.
`promisify` returns a function that appends a callback and resolves with its
second argument. A truthy first argument or an exception thrown by `fn`
rejects the promise. A function with a `__promisify__` member returns that
member instead. Passing anything else throws.

`isDeepStrictEqual` compares numbers like `Object.is`, arrays by length and
elements, plain objects by their own enumerable keys and dates by their time.
Cyclic data is supported. Maps, sets, typed arrays and prototypes are outside
this subset.

## Native processes

Process bindings for Ziran on Linux and Android: the argument words, one
environment variable, the running executable path, and fork/exec/poll for
short-lived helper children. The Workbook app uses spawn/poll to run its
`cell` ODS writer without blocking the UI; everything else is read-only host
fact access.

- Sources: `process.c` (C natives), `process.ts` (typed surface).
- Registration: `zx_process_register` binds `process.argv`, `process.exePath`,
  `process.env`, `process.spawn`, `process.poll` and `process.wait`.

`poll` returns -1 while the child runs, -2 when it was already reaped, -3 on
errors, and otherwise the exit status (128 plus the signal number when the
child was killed). `spawn` never waits; use `poll` from the frame loop. A
program name without a slash is looked up on `PATH`, like `execvp`.
`wait(pid)` blocks until the child exits and returns the same statuses.
Both operations accept only children of this runtime's `spawn` binding.

The Linux process value service tracks its own `child: "start"` and
`child: "spawn"` calls. Spawn uses libc file actions and attributes, with
`addclosefrom_np` (glibc 2.34+) to isolate the child from runner descriptors.
Only standard streams, null devices and opaque pipe endpoints can seed the
child descriptor table. The service applies ordered open, close, dup2, chdir
and fchdir actions to that table before exec. Its
`child: "waitpid"` request takes `pid` and `options` and returns `[errno]` on
failure or `[0, pid, status]` with the raw Linux wait word. A zero PID means
no event was ready. The `wait4` operation appends the kernel's resource usage
in `getrusage` field order when a child reports an event. Group and any-child
waits scan only tracked children. `waitid` takes `type`, `id` and `options`
and returns `[0, pid, uid, code, status]` or `[errno]`. A PID descriptor
requires an opaque handle from this service. `WNOWAIT` keeps the child
available for a subsequent wait.
The existing `child: "wait"` consumes the same entries and returns exit codes.
Capture handles retain exclusive ownership of their children.

On Linux, `{child: "fork"}` resumes the same ZX image in both processes.
The parent receives `[0, pid]`, the child `[0, 0]`, and a failed request
returns `[errno, 0]`. Extra fields are rejected. The provider calls libc
`fork()` only when `/proc/self/status` reports one thread and `SIGCHLD`
uses the default disposition without `SA_NOCLDWAIT`. Otherwise it returns
`ENOTSUP`. Only the parent tracks the new PID. The child starts with no
wait or signal rights over siblings, including through other bindings.
Closing an inherited capture releases only the local descriptor.

Linux `child` requests `setuid` and `setgid` take an unsigned `id`, `setgroups`
takes an array of unsigned `groups`, and `chroot` takes a host `path`. They
act on the calling process under its existing kernel permissions. The host
root change does not remap the image's in-memory files. `execvp` replaces a
single-threaded runner using `path`, `args` and `env`. It searches the supplied
PATH and closes private descriptors on exec. These operations return the
kernel error on failure. The C adapter requires unchanged standard streams
and rejects other inheritable image descriptors with `ENOTSUP`.

Linux `child: "signal"` accepts a tracked PID or the negative ID of a group
created at spawn. Reaping the leader revokes group access. The service checks
parentage with `waitid` and uses pidfds for delivery. A new session allows
kernel group delivery (Linux 6.9+), including after the leader exits. In a
shared session unrelated processes can join the group, so delivery covers
tracked members and descendants verified through `/proc` at signal time.
This scan is not atomic with fork and cannot authorize orphaned descendants.

Linux `pidfd_open` requires a positive PID still in the calling service's
child table. `poll` accepts only opaque pidfds and exported pipe endpoints
from that runtime. It uses kernel `ppoll` and never consumes a wait status.
`pidfd_close` releases the handle independently of reaping. Unsupported
kernels return `ENOSYS`.

`access(path)` reports existence, `mkdir(path)` creates one directory,
`unlink(path)` removes a file and `rename(from, to)` renames it. The
Workbook save flow uses them for its atomic temp-file rename and cleanup.

`exit(status)` ends the current process with the given status, flushing
buffered output. Headless tools use it for real exit codes; the GUI host
never calls it.

`readSecret(prompt)` reads one line without echo. On a terminal it writes the
prompt to stderr, turns off echo, canonical input and signal keys, and treats
Backspace and Ctrl-U as edits. It restores the terminal settings before
returning and when SIGHUP, SIGINT, SIGQUIT or SIGTERM arrives, then exits with
128 plus the signal number. Without a terminal it reads one line as typed.
Ctrl-C, Ctrl-D, a NUL byte, a line of 1024 bytes or more and an unreadable
input return null. The read buffer is cleared before returning.
`writeError(text)` writes text to stderr without a newline and reports
whether all of it was written.
`readText(path, maxBytes)` reads a regular file of at most `maxBytes` bytes,
up to 16 MiB, as UTF-8 text. It returns null when the file does not exist and
undefined when it is not a regular file, is larger than the limit or cannot be
read. The read buffer is cleared before returning. `readInput(maxBytes)`
reads standard input to its end in the same way and returns undefined when it
is longer than the limit or cannot be read.

`argv()` keeps every argument word as given, including empty words.
`env(name)` treats an empty value like an unset one, and `envExact(name)`
returns an empty value as the empty string.

`writeNewText(path, text)` creates a new file with mode 0600, writes up to
16 MiB of UTF-8 text and fsyncs it before closing. Existing paths, including
symlinks, are refused without changing them. A failed new write removes its
partial file and returns false. `sleep(milliseconds)` blocks a headless
process for 0 through 60000 milliseconds; it resumes after interrupted waits.

## Bounded binary files and leases

Import these operations from `ziran/process/process`. They throw on invalid
arguments and host failures; missing file reads and lock contention have the
explicit results below. Existing APIs retain their behavior.

| API | Contract |
| --- | --- |
| `readRegular(path, maximumBytes, followLinks = false)` | Owned `Uint8Array`, or `null` only for `ENOENT`. Limit 0 through 16 MiB. Opens nonblocking, rejects nonregular files, verifies exact EOF and unchanged device/inode/size/mtime/ctime around the read. The final path component cannot be a symlink unless explicitly opted in. |
| `readDescriptor(fd, maximumBytes)` | Owned bytes through EOF, with the same limit and one extra byte to detect overflow. Retries `EINTR`; retains the descriptor even on failure. |
| `readInto(fd, buffer, offset, length)` | One partial binary read into the caller's `Uint8Array` view and selected range, returning bytes read or zero at EOF. Length is at most 16 MiB. Retries `EINTR`, retains the descriptor, and does no framing or read-ahead. A pipe writer can remain open. |
| `snapshot(path, followLinks = false)` | `FileSnapshot`, or `null` only for `ENOENT`. Exact decimal strings for `device`, `inode`, and signed nanosecond `modified`/`changed`; safe integer `size`; permission `mode`; `kind` is `file`, `directory`, `symlink` or `other`. Default uses `lstat`. |
| `executable(path)` | Whether the resolved path is a regular file executable by the caller. |
| `privateDirectory(path)` | Recursively creates missing directories at 0700, without traversing symlink components, and repairs the final owned directory to 0700. Rejects root, `.` and `..` components. Existing intermediate modes are preserved. |
| `atomicWrite(path, bytes, maximumBytes = 16777216)` | Writes the selected byte view to an exclusive 0600 stage in the same parent, fsyncs it, renames it over the destination and fsyncs the parent. Removes an unpublished stage on failure. |
| `temporaryDirectory(parent, prefix)` | `mkdtemp` under the caller's parent, with final mode 0700; returns its path. Prefix is a basename of 1 through 128 bytes. |
| `renameNoReplace(source, target)` | Atomic Linux `renameat2(RENAME_NOREPLACE)`. Existing destinations and unsupported hosts/filesystems throw; there is no check-then-rename substitute. |
| `copyExclusive(source, target, expectedBytes)` | Streams a stable regular source into a new 0600 destination, verifies exact size/EOF and unchanged metadata, then fsyncs it. Refuses a final source symlink or existing destination; removes a partial new file on failure. |
| `tryFileLock(path)` | Exclusive nonblocking OS file lease, or `null` only on contention. Creates a regular lock file at 0600 if missing; refuses a final symlink. |
| `withExclusiveLock(path, asyncOperation)` | Asynchronously waits for the file lease, holds it across awaits, returns the callback result, and releases it on fulfillment or rejection. |
| `createMutex()` | A shared synchronous mutex with `acquire(): Lease`. A reentrant acquisition throws. Acquire and close on the same OS thread; never await while held. |

Every `Lease` has idempotent `close()`. Share the same mutex instance among
callers. Keep a file lock's pathname stable: replacing or unlinking its inode
would create a different lock. File leases never unlink the lock file.

Paths are nonempty UTF-8 strings of at most 4096 bytes without NUL. Operations
that open a single path prevent following the final component, not arbitrary
ancestor substitutions. Use caller-owned, stable parent directories. A failure
of the final parent fsync in `atomicWrite` is reported after publication, so
the destination can already contain the new bytes. Copy fsync covers the file,
not publication durability of its parent. Snapshot checks detect observed
changes; they do not lock the source against writers.

## Terminal programs

Import `open`, `close`, `size`, `read` and `write` from `ziran/process/console`
to draw in the terminal a program was started in. `open(leave)` turns off line
editing, echo and Ctrl+C, so every key arrives as input. It returns `false` when
input or output is not a terminal. `close` writes `leave` and restores the
terminal. That also happens when the program ends without it or is stopped by
SIGHUP, SIGINT, SIGQUIT or SIGTERM.

`read(milliseconds)` waits for input and returns it as text. It returns `""`
when nothing came or the window changed, and `null` when the terminal is gone.
A character that arrives in two parts is returned whole. `size()` returns
`columns` and `rows`, or `null`. It is tested on Linux; Android uses the same code. In a
browser `open` returns `false`. Windows has no such provider yet.

Draw and decode keys with `ziran/terminal/tui`. The SDK's
`examples/terminal-list` uses both.

## Whole folders

Import `walk`, `copy` and `resolve` from `ziran/process/folders`. They work on
Linux, Android and the files of a web program.

```ts
const { entries, problems, truncated } = walk("src", { depth: 3, skipHidden: true });
copy("src", "backup/src", { recursive: true });
```

`walk` lists what is below a folder, a level at a time and by name within each
folder. Every entry has its `path` and says whether it is a `folder`. Links to
files, broken links and special files are left out, and `followLinks` enters
folders behind links, each of them once. `depth` (64), `folders` (10,000) and
`entries` (100,000) limit the work. `truncated` says that a limit was reached.
Parts that cannot be read are in `problems`. Only an unusable root throws.

`copy` keeps permissions and copies a link as a link. It merges folders into
existing ones and leaves out special files. It refuses to copy a file onto itself
or a folder into itself, also through links. `resolve` resolves the part of a path
that exists and keeps the rest, so it also works for a path that is yet to be
created.

Native callers include `folders-host.h`. `zx_process_walk` reports raw path
bytes to a callback and can be cancelled.

## Bounded child capture

`ziran/process/children.c` exports `runCapture`, `spawn` and `poll` directly
for ZX callers. `process.ts` reexports the same functions. The C99 module
uses ZX delays and the existing host child table and capture handles, keeping
descriptor ownership and process group cleanup in one provider.

`runCapture(argv, options): Promise<CaptureResult>` takes an owned snapshot of
argument words and the inherited environment. It applies `unsetEnvironment`
and the string-valued `environment` record before execution. `PATH` lookup
uses that resulting environment. There is no shell interpretation, including
for executable text without an interpreter. Standard input and standard error
are `/dev/null`; standard output is binary.

`CaptureOptions` requires integer `timeoutMs` (1 through 2147483647) and
`outputLimit` (1 through 16 MiB). Optional `cancelled(): boolean` is checked
by `runCapture` before startup, between polls and before returning. Its errors
also trigger cleanup. `CaptureResult` is `{code: number, output: Uint8Array}`;
nonzero exits are results, not policy errors. Signal exits use 128 plus the
signal number. The output remains owned after the capture closes.

`startCapture(argv, options): Capture` exposes `poll(): CaptureResult | null`,
`cancel()` and `close()` for explicit scheduling. Poll drains bounded chunks
and checks the monotonic deadline and byte cap; callers must keep polling or
close the capture. `runCapture` polls asynchronously every 5 ms. Timeout,
overflow, cancellation, explicit close and normal completion kill the child's
process group and reap its direct child. Close and cancel are idempotent.
A direct child that changes its process group is still killed on cancellation;
descendants that deliberately leave the original group are outside this API's
group cleanup contract. This API does not change the host's child-reaper policy.

There are at most 256 argv words, 4096 environment words, and 1 MiB each of
argv/environment text, including terminators. NUL is rejected. Executable
candidates from PATH are also bounded to 4096 entries and 1 MiB total.

## Implementation and focused checks

The existing text reads and Node-compatible whole-file operations do not
provide bounded binary reads with stable metadata, durable private replacement,
leases across awaits, or bounded process-group capture. The new host files
reuse ZX's owned numeric arrays, POSIX file/descriptor operations, `flock`,
pthread mutexes, fork/execve and Linux no-replace rename. TypeScript supplies
only async orchestration. No new third-party dependency or application policy
is included. The host additions compile against Android API 21. Browser hosts
explicitly reject OS child capture and OS leases/mutexes; no-replace rename
requires the Linux syscall. Linux permission repair uses the selected inode
through `/proc/self/fd` and reports failure if that host facility is unavailable.

Run `python3 tests/run.py` in this repository with an already built SDK compiler
and runtime archive. It compiles only this module's test host, then compiles
and executes `tests/typed.ts` in a fresh ZX runtime. Tests use real files,
pipes, child processes, thread/process contention and deterministic real-file
mutation during reads. They verify cleanup, descriptor ownership, binary view
ranges, exact nanoseconds, symlink opt-in, private publication, async lock
settlement, argv/environment ownership and capture failures.

`CFLAGS='-fsanitize=undefined -fno-omit-frame-pointer' python3 tests/run.py`
passes both phases. AddressSanitizer plus UndefinedBehaviorSanitizer passes
the native phase with `--native-only`; full async ZX execution reports an ASan
stack-switching failure in the existing SDK context runtime, whose archive is
not rebuilt by these tests. Android execution and browser execution are not
covered by this Linux test harness.

`openRegularFile(path, followLinks = false)` owns a descriptor for a regular file.
Its `snapshot()` returns the same exact identity and timestamps as `snapshot`;
`read(offset, maximumBytes)` returns independent bytes (at most 64 KiB), supports
positioned reads beyond 4 GiB on 64-bit hosts and returns an empty view at EOF.
It checks device, inode, size, mtime and ctime before and after every read. A
change or read failure closes the descriptor and throws. Call idempotent `close`
in `finally`; collection also closes unreachable readers. Symlinks require
explicit opt-in; directories and special files are rejected without blocking.
This allows bounded streaming digests and upload staging without opening or
buffering entire source files. Cancellation remains the caller's policy between
reads, and no source is modified.

C programs include `ziran/process/command-line.h` and call
`ziran_command_argument(1)` for the first argument, because ZX starts `main`
without any.

`python3 tests/reader_check.py` exercises the reader from C99, JavaScript,
TypeScript, Python and Java source, saved ZX and same-image native programs.
The Lua case remains in this matrix and reports unavailable until Lua is restored
through `ziran/lua`; it is not counted as passing. The frontend runner rejects
verification when the compiler or runner changes during the checks.
Use `--frontend typescript`, `c99`, `javascript`, `python` or `java` to run one
segment, with its own source, saved-image and native checks and hash guard.

On Windows the `process` entry provides `argv`, `exePath`, `env` and `envExact`.
It uses the Windows system APIs `CommandLineToArgvW`, `GetModuleFileNameW`
and `GetEnvironmentVariableW` with the ZX runtime's UTF-16 strings. No
third-party parser is bundled. The existing `platform/process.h` API manages
children and does not supply the current program’s argument list. Child,
terminal and filesystem bindings are outside this Windows provider.

### Renderer restrictions on Linux x86-64

Use the process file service in a disposable single-threaded child. Each request
sets `file` to an operation below. Check `error` before continuing. `value` is
zero on success except for the two operations that return opaque handles.

- `sandbox:unshare` creates user and network namespaces together.
- `sandbox:create` takes a nonzero Landlock ABI v1 `access` mask (bits 0–12).
  `sandbox:path` takes a `path` and opens an O_PATH reference without following
  procfs magic links. The service owns up to 64 live handles.
- `sandbox:add` takes a ruleset `handle`, path `parent` and allowed `access`.
  Use `sandbox:close` with `handle` to release either kind.
- `sandbox:no-new-privs` sets the irreversible privilege restriction.
  `sandbox:restrict` applies the ruleset `handle` to the calling thread.
- `sandbox:filter` takes `data` containing 1–4096 native Linux `sock_filter`
  instructions as ZX bytes. The kernel verifies the program and installs it
  with flags zero. The caller supplies the complete policy, including arch checks.
  The `seccomp` entry below writes such programs.

These calls reuse the process service lifetime and file errors and invoke the
Linux UAPI directly. No policy library or guest syscall dispatcher is involved.
Close unneeded descriptors before lockdown. Landlock does not revoke existing
open files, and a filter takes effect before the service returns to its caller.

### System call filters

`seccomp.filter(architecture, rules, matched, otherwise, refuseX32)` turns rules
into the bytes of a filter program. A rule names the number of a call and up to
32 tests of its arguments. It applies when all tests hold, and always without
tests. Actions are `"allow"`, `"kill"` or the errno that the call returns.

```ts
import { filter } from "ziran/process/seccomp";

// connect(2) fails with EPERM, and socket(2) for anything except AF_UNIX.
const program = filter(
  "x86_64",
  [{ call: 42 }, { call: 41, tests: [{ argument: 0, compare: "!=", value: 1 }] }],
  1,
  "allow",
  true,
);
```

Tests compare the lower 32 bits of an argument, or all 64 with `wide`. Calls of
another architecture kill the process. The x32 calls of x86-64 have numbers of
their own that rules do not cover; `refuseX32` treats them all as matched. The
entry only writes numbers, so it works on every target and for every supported
architecture. C programs include `seccomp.h` and call `ziran_seccomp_build`,
whose steps have the layout of `struct sock_filter`. `tests/seccomp.c` runs
random programs and compares their decisions with the rules.

### Shared stream memory on Linux

Create `stream:memory` with `flags` 2 (allow sealing), then set its length
with `fd:ftruncate`. Use that stream memory ID as `fd` for `fd:seals` with
`add` 6 to prevent shrinking and growing. `add` accepts seal masks 0–7 or
−1 to query the current seals. `fd:map` requires both size seals and maps the
whole file read/write with `MAP_SHARED`, from one byte through 64 MiB.

The returned callable reads an unsigned little-endian number with `(offset,
width)` or writes the low bytes of a signed or unsigned 32-bit integer with
`(offset, width, value)`. Widths are 1–4 bytes. Writes and zero-argument
disposal return zero. Invalid calls return negative errno. Closing the ID
leaves existing mappings usable until disposal or finalization. Synchronize
readers and writers separately. Multi-byte operations are not atomic.
