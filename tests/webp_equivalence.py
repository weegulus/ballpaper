#!/usr/bin/env python3
"""Compare separate bundled/system decoder processes, including dimensions."""
import subprocess as sp
import sys
import tempfile
from pathlib import Path

bundled, reference = (str(Path(p).resolve()) for p in sys.argv[1:3])
with tempfile.TemporaryDirectory(prefix='ballpaper-webp-pixels-') as temporary:
    root = Path(temporary)
    sp.run([reference, 'generate', str(root/'inputs')], check=True)
    inputs = sorted((root/'inputs').glob('*.webp'))
    for directory in sys.argv[3:]:
        inputs.extend(sorted(Path(directory).rglob('*.webp')))
    comparisons = 0
    for source in inputs:
        for size in (1, 17, 128, 256, 512, 1024, 4096):
            sp.run([reference, str(source), str(size), str(root/'reference')], check=True)
            sp.run([bundled, str(source), str(size), str(root/'bundled')], check=True)
            if (root/'reference').read_bytes() != (root/'bundled').read_bytes():
                raise AssertionError(f'WebP pixels differ: {source}, tier {size}')
            comparisons += 1
    print(f'{len(inputs)} images, {comparisons} byte-identical scaled/unscaled comparisons')
