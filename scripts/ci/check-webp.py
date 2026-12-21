#!/usr/bin/env python3
"""Check that installed ELF executables use a private, statically linked WebP.

Inspect direct dependencies, not ldd's transitive list: FFmpeg may independently
load the distribution's libwebp, which must not bind to Ballpaper's private copy.
"""
import argparse
import re
import subprocess
from pathlib import Path


def check(path):
    dynamic = subprocess.check_output(['readelf', '--dynamic', '--wide', str(path)], text=True)
    needed = re.findall(r'\(NEEDED\).*\[([^]]+)\]', dynamic)
    unexpected = [name for name in needed if name.startswith(('libwebp', 'libsharpyuv'))]
    if unexpected:
        raise ValueError(f'{path}: system WebP dependency: {unexpected}')
    symbols = subprocess.check_output(['readelf', '--dyn-syms', '--wide', str(path)], text=True)
    for line in symbols.splitlines():
        fields = line.split()
        if len(fields) >= 8 and fields[0].endswith(':'):
            name = fields[7].split('@')[0]
            if name.startswith(('WebP', 'VP8', 'SharpYuv')):
                raise ValueError(f'{path}: WebP symbol is not private: {name}')
    print(f'{path}: no direct system WebP dependency or exported WebP symbols')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executables', nargs='+', type=Path)
    args = parser.parse_args()
    for executable in args.executables:
        check(executable)
