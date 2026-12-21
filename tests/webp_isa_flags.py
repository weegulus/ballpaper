#!/usr/bin/env python3
"""Prevent a build-system import from leaking SIMD flags into generic code."""
import json
from pathlib import Path
import shlex
import sys

entries = json.loads(Path(sys.argv[1]).read_text())
assert entries, 'Missing WebP compiler commands'
for entry in entries:
    source = Path(entry['file']).name
    arguments = entry.get('arguments') or shlex.split(entry['command'])
    for flag, suffix in (('-mavx2', '_avx2.c'), ('-msse4.1', '_sse41.c')):
        if flag in arguments and not source.endswith(suffix):
            raise AssertionError(f'{flag} leaked into {source}')
print(f'{len(entries)} compile commands preserve SIMD source boundaries')
