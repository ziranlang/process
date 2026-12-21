#!/usr/bin/env python3
"""Compile only this provider and its consumer; reuse the SDK compiler/archive."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

MODULE = Path(__file__).resolve().parents[1]
SDK = MODULE.parents[1]
build = MODULE / "build"
build.mkdir(exist_ok=True)
binary = build / "process-focused"
command = shlex.split(os.environ.get("CC", "cc")) + shlex.split(os.environ.get("CFLAGS", "")) + [
    "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g",
    "-I" + str(SDK / "src"), str(MODULE / "tests/focused.c"),
    str(MODULE / "process.c"), str(SDK / "src/zx/context.c"),
    str(SDK / "build/libzx.a"), "-lm", "-ldl", "-lpthread", "-o", str(binary),
]
subprocess.run(command, check=True)
image = build / "typed.zx"
native_only = sys.argv[1:] == ["--native-only"]
if not native_only:
    subprocess.run([str(SDK / "build/ziran-compile"), "encode", str(MODULE / "tests/typed.ts"), "-o", str(image)], check=True)
environment = dict(os.environ, ZX_PROCESS_REMOVE="remove-me")
with tempfile.TemporaryDirectory(prefix="process-", dir=os.environ.get("TMPDIR")) as root:
    subprocess.run([str(binary), root, "--native-only" if native_only else str(image)], check=True, timeout=15, env=environment)
    assert not any(path.name.startswith(".zx-write-") for path in Path(root).rglob("*")), "staging file leaked"
