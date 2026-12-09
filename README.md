# process

Process bindings for Tao on Linux and Android: the argument words, one
environment variable, the running executable path, and fork/exec/poll for
short-lived helper children. The Workbook app uses spawn/poll to run its
`cell` ODS writer without blocking the UI; everything else is read-only host
fact access.

- Sources: `process.c` (C natives), `process.ts` (typed surface).
- Registration: `zx_process_register` binds `process.argv`, `process.exePath`,
  `process.env`, `process.spawn` and `process.poll`.

`poll` returns -1 while the child runs, -2 when it was already reaped, -3 on
errors, and otherwise the exit status (128 plus the signal number when the
child was killed). `spawn` never waits; use `poll` from the frame loop.

`exit(status)` ends the current process with the given status, flushing
buffered output. Headless tools use it for real exit codes; the GUI host
never calls it.
