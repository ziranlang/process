# Process source review

Internal source review dated 2026-12-10 at `93db6a5`.

The typed entry reads the argument words, including empty ones, environment
values with or without empty-as-unset, and executable path, spawns, polls and
waits for children, exits, checks, creates, removes and renames paths, reads one
secret line without echo, reads bounded text files and standard input and writes
to stderr. The C natives run on Linux and Android.

Local checks built a command-line program with this module under
AddressSanitizer and UndefinedBehaviorSanitizer and drove readSecret through a
pseudo-terminal. Typed input was never echoed, Backspace and Ctrl-U edited the
line, Ctrl-C and Ctrl-D returned null, SIGTERM and SIGHUP exited with 143 and
129, and echo and canonical input were restored after every case. Piped input
returned the line, a 2000-byte line returned null, and writeError reached stderr
on the terminal and through a pipe. readText returned the contents of regular
files and symbolic links to them within the limit, null for a missing file, and
undefined for a file over the limit, a directory, a FIFO and /dev/zero, and it
read /proc files that report a size of zero. argv returned empty words, a
5000-byte word and 700 words unchanged, and envExact returned an empty value as
the empty string while env returned null. readInput returned piped and
redirected input within the limit, an empty input as the empty string, and
undefined for input over the limit and for a directory on standard input.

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

### PROCESS-4 readText reads any path the caller names

Low severity. `process.c`, `process.ts`.

readText follows symbolic links and reads any regular file the process can open,
including files under /proc.

Hosts pass only paths they chose or the user named on the command line, never
paths from a guest or a document.

The manifest follow-up at `fa5ecb39c801` verified the description edit. All
other manifest fields and reviewed source fingerprints matched.

## Scope limits

Android builds compile these natives but have no terminal, so readSecret reads
standard input there.

The review does not cover programs started through spawn.

[Reviewed C natives](https://git.waozi.xyz/ziran/process/src/commit/93db6a5bd07036b43950cb51eebed90ff4f28221/process.c)
[Reviewed typed entry](https://git.waozi.xyz/ziran/process/src/commit/93db6a5bd07036b43950cb51eebed90ff4f28221/process.ts)
