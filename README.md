# process

Process bindings for Tao on Linux and Android: the argument words, one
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
