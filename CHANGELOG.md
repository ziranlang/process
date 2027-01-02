# Changelog

## Unreleased
- Linux PCM playback accepts bounded interleaved samples and fixed configuration records through the file service.
- Bind private IPv4 streams and datagrams to loopback, query their ports, accept connections and shut down either direction.
- Linux programs can set credentials, change the host root and replace themselves with `execvp` under the caller’s permissions.
- Take over the terminal a program runs in with `ziran/process/console`: single keys, size, input and output, restored at the end even after a signal.
- List whole folders within limits, copy files, links and folders, and resolve paths whose last parts are missing with `ziran/process/folders` or `folders-host.h`.
- Build Linux system call filters from rules about calls and their arguments with `seccomp.filter` or `seccomp.h`.
- Read Linux directory records and resume enumeration at full-width directory offsets.
- Keep sandboxed metadata reads and atomic saves compatible with Linux syscall filters, preserving nanosecond file times.
- Linux programs can map size-sealed stream memory and share updates across fork after closing the handle.
- Linux x86-64 renderers can restrict themselves with Landlock, seccomp and isolated user and network namespaces.
- Linux programs can fork from a single thread and inspect their own children with `waitid`, including by pidfd.
- Listen, connect and poll TCP streams on Linux IPv4 and IPv6 loopback addresses.
- Exchange bounded messages on private Linux Unix-domain stream and sequenced-packet pairs.
- Create anonymous Linux memory files and share service-owned buffers over Unix streams.
- Browser programs can use process file operations on the WebAssembly filesystem.
- ZX C99 and TypeScript callers share asynchronous child capture, spawn and poll. Pipe writes accept Uint8Array data and byte strings.
- Native POSIX programs can find executable files in PATH order.
- Native POSIX callers can resolve canonical hostnames and existing filesystem paths.
- Compare absolute POSIX paths with `relativeLexical` while retaining parent components.
- Native POSIX callers can read account fields together in one reentrant lookup.
- Spawn Linux children with file actions, attributes and pipes, poll pidfds and pipes, signal owned children and groups, wait for children and read resource usage, exit, signal, stop and continuation status from C.
- Inspect the execution platform, CPU affinity and managed heap size (including browser pages with heap measurements) and request collection from portable programs.
- Open files beneath directory handles, raise debugger traps, create pipes and launch children with explicit argument and environment vectors on Linux.
- Use file links, ownership, timestamps, descriptor offsets and path or descriptor truncation through the process service.
- Query process identity, environment and working directory from portable C programs.
- Read standard input and write byte arrays to standard output and error with typed stream functions.
- Native commands can resolve symbolic links and read or write binary files as ZX byte strings.
- C programs can read their arguments with `ziran_command_argument` from `command-line.h`.
- Read Windows launch arguments, program paths and environment variables as Unicode.
- Schedule and cancel callbacks on the ZX event loop without a window.

- Restore the TypeScript types of `util`, `timers-promises` and `async-hooks`.
- Add owned regular-file readers with 64 KiB positioned reads, exact descriptor
  snapshots and change detection before/after each read, without whole-file buffers.

- Add owned bounded regular-file and descriptor binary reads, partial reads
  into caller byte views, exact file metadata and explicit symlink opt-in.
- Add private recursive directories, durable atomic byte replacement,
  temporary directories, exclusive stable copies and no-replace rename.
- Add OS file leases across async callbacks and a real shared synchronous mutex.
- Add owned argv/environment binary capture with deadlines, cancellation,
  output limits, process-group cleanup and direct-child reaping.
- Verify real host operations and freshly compiled TypeScript, including
  contention, mutation, lifetime, error and cleanup paths.
