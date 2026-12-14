# process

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

A failure is an error with Node's `code`, `errno`, `syscall`, `path` and
message, such as `ENOENT: no such file or directory, open '/missing'`. The
promise functions perform the operation when called and settle with its
result. Streams, watchers, links and `Date` fields of `stat` are outside this
subset. A browser host rejects file requests.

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
