#!/usr/bin/env python3
"""Exercise one host reader through every frontend and all three execution paths."""
import hashlib
import json
import argparse
from pathlib import Path
import subprocess

MODULE = Path(__file__).resolve().parents[1]
SDK = MODULE.parents[1]
BUILD = MODULE / 'build'

def run(*args):
    subprocess.run([str(a) for a in args], cwd=MODULE, check=True, timeout=300)

def main():
    frontends = {'typescript': 'reader.ts', 'c99': 'reader.c', 'javascript': 'reader.js',
                 'lua': 'reader.lua', 'python': 'reader.py', 'java': 'ReaderCheck.java'}
    parser = argparse.ArgumentParser()
    parser.add_argument('--frontend', choices=frontends)
    options = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    # Build first so the launcher can refresh its compiler before the guard.
    selected = [options.frontend] if options.frontend else list(frontends)
    initial = MODULE / 'tests' / frontends[selected[0]]
    label = initial.suffix[1:]
    run(SDK / 'ziran', 'build', initial, '-o', BUILD / f'reader-{label}.zx')
    run(SDK / 'ziran', 'build', BUILD / f'reader-{label}.zx', '--target', 'native', '-o', BUILD / f'reader-{label}-native')
    subprocess.run(['make', '-s', '-j1', 'build/ziran-run'], cwd=SDK, check=True)
    inputs = [MODULE / p for p in ('README.md', 'process.ts', 'process.c', 'files-host.c', 'io-internal.h',
              'tests/reader.ts', 'tests/reader.js', 'tests/reader.c', 'tests/reader.lua',
              'tests/reader.py', 'tests/reader_binding.c', 'tests/reader_check.py',
              'tests/ReaderCheck.java', 'tests/java.bindings')]
    inputs += [SDK / 'build' / p for p in ('ziran-compile', 'ziran-run', 'libzx.a')]
    def fingerprint():
        return {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
    before = fingerprint()
    print('Toolchain before:', {p: h for p, h in before.items() if str(SDK / 'build') in p}, flush=True)
    failures = []
    for name in selected:
        entry = MODULE / 'tests' / frontends[name]
        suffix = entry.suffix[1:]
        image = BUILD / f'reader-{suffix}.zx'
        binary = BUILD / f'reader-{suffix}-native'
        try:
            run(SDK / 'ziran', 'run', entry)
            run(SDK / 'ziran', 'build', entry, '-o', image)
            run(SDK / 'ziran', 'run', image)
            run(SDK / 'ziran', 'build', image, '--target', 'native', '-o', binary)
            run(binary)
        except subprocess.CalledProcessError:
            failures.append(name)
    after = fingerprint()
    report = BUILD / 'reader-check.json'
    records = json.loads(report.read_text()) if report.exists() else {}
    records[options.frontend or 'all'] = {'before': before, 'after': after,
                                        'stable': before == after, 'failures': failures}
    report.write_text(json.dumps(records, indent=2) + '\n')
    print('Toolchain after:', {p: h for p, h in after.items() if str(SDK / 'build') in p}, flush=True)
    if after != before:
        raise RuntimeError('Process reader implementation/toolchain changed during verification')
    if failures:
        raise RuntimeError('Frontend verification failed: ' + ', '.join(failures))

if __name__ == '__main__':
    main()
