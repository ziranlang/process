#!/usr/bin/env python3
"""Compile only this provider and its consumer; reuse the SDK compiler/archive."""
import os
import hashlib
import json
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

MODULE = Path(__file__).resolve().parents[1]
SDK = MODULE.parents[1]
build = MODULE / "build"
build.mkdir(exist_ok=True)
subprocess.run(["make", "-s", "-j1", "build/libzx.a"], cwd=SDK, check=True)
binary = build / "process-focused"
command = shlex.split(os.environ.get("CC", "cc")) + shlex.split(os.environ.get("CFLAGS", "")) + [
    "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g",
    "-I" + str(SDK / "src"), str(MODULE / "tests/focused.c"),
    "-I" + str(MODULE.parent / "host"), str(MODULE.parent / "host/services.c"),
    str(MODULE / "command-host.c"), str(MODULE / "process.c"), str(SDK / "src/zx/context.c"),
    str(SDK / "build/libzx.a"), "-lm", "-ldl", "-lpthread", "-o", str(binary),
]
subprocess.run(command, check=True)
image = build / "typed.zx"
native_only = sys.argv[1:] == ["--native-only"]
if not native_only:
    subprocess.run([str(SDK / "ziran"), "build", str(MODULE / "tests/typed.ts"), "-o", str(image)], check=True)
inputs = [MODULE / name for name in ("process.c", "command-host.c", "child-host.h", "child-wait.h", "process.ts", "children.c", "files-host.c", "folders-host.c", "folders-host.h", "console-host.c", "capture-host.c", "io-internal.h", "tests/focused.c", "tests/typed.ts", "file-host.h", "directory-host.h", "tests/file-paths.h", "tests/sandbox.h", "tests/stream-map.h", "stream-map-host.h")]
inputs += [SDK / name for name in ("build/ziran-compile", "build/libzx.a")]
def fingerprint():
    return {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
before = fingerprint()
print('Toolchain before:', {p: h for p, h in before.items() if str(SDK / 'build') in p}, flush=True)
environment = dict(os.environ, ZX_PROCESS_REMOVE="remove-me")
with tempfile.TemporaryDirectory(prefix="process-", dir=os.environ.get("TMPDIR")) as root:
    subprocess.run([str(binary), root, "--native-only" if native_only else str(image)], check=True, timeout=15, env=environment)
    assert not any(path.name.startswith(".zx-write-") for path in Path(root).rglob("*")), "staging file leaked"
    if not native_only:
        folder = Path(root) / "folders"
        folder.mkdir()
        (folder / "up").symlink_to("..")
        subprocess.run([str(SDK / "ziran"), "run", str(MODULE / "tests/folders.ts"), str(folder)], check=True, timeout=60)
after = fingerprint()
(build / 'process-check.json').write_text(json.dumps({'before': before, 'after': after, 'stable': before == after}, indent=2) + '\n')
print('Toolchain after:', {p: h for p, h in after.items() if str(SDK / 'build') in p}, flush=True)
if after != before:
    raise RuntimeError("Process implementation/toolchain changed during verification")
