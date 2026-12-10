# Process source review

Internal source review dated 2026-12-10 at `3bb6ebd`.

The typed entry reads the argument words, environment and executable path,
spawns, polls and waits for children, exits, checks, creates, removes and
renames paths, reads one secret line without echo and writes to stderr. The C
natives run on Linux and Android.

Local checks built a command-line program with this module under
AddressSanitizer and UndefinedBehaviorSanitizer and drove readSecret through a
pseudo-terminal. Typed input was never echoed, Backspace and Ctrl-U edited the
line, Ctrl-C and Ctrl-D returned null, SIGTERM and SIGHUP exited with 143 and
129, and echo and canonical input were restored after every case. Piped input
returned the line, a 2000-byte line returned null, and writeError reached stderr
on the terminal and through a pipe.

## Open findings

### PROCESS-1 A returned secret lives in the runtime heap

Low severity. `process.c`, `process.ts`.

readSecret clears its read buffer, but the returned string is a runtime value
that stays in memory until the collector reuses it.

Callers keep the secret only as long as they need it and avoid copying it into
other values.

### PROCESS-2 spawn runs any program the caller names

Medium severity. `process.c`, `process.ts`.

spawn looks up a bare program name on PATH and passes the given arguments to
exec. The module does not restrict which program runs.

Hosts pass only program names and arguments they chose, never values from a
guest or a document.

### PROCESS-3 readSecret ends the process on a termination signal

Low severity. `process.c`.

While prompting on a terminal, the module replaces the SIGHUP, SIGINT, SIGQUIT
and SIGTERM handlers, restores the terminal and exits with 128 plus the signal.
The previous handlers return afterwards.

Use readSecret in command-line programs that accept ending on these signals
while prompting.

## Scope limits

Android builds compile these natives but have no terminal, so readSecret reads
standard input there.

The review does not cover programs started through spawn.

[Reviewed C natives](https://git.waozi.xyz/ziran/process/src/commit/3bb6ebd259ec7b458c234a33c241474e9b700054/process.c)
[Reviewed typed entry](https://git.waozi.xyz/ziran/process/src/commit/3bb6ebd259ec7b458c234a33c241474e9b700054/process.ts)

The manifest follow-up at `fa5ecb39c801` verified the description edit.
All other manifest fields and reviewed source fingerprints matched.
