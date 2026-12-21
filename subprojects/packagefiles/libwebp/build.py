"""Build private archives without translating CMake's per-source CPU flags."""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess as sp

parser = argparse.ArgumentParser()
parser.add_argument('--cmake', required=True)
parser.add_argument('--source', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--compiler', required=True)
parser.add_argument('--c-arg', action='append', default=[])
args = parser.parse_args()
source, output = args.source.resolve(), args.output.resolve()
build = output/'cmake-build'
options = {
    'CMAKE_C_COMPILER': args.compiler,
    'CMAKE_C_FLAGS': shlex.join(args.c_arg),
    'CMAKE_BUILD_TYPE': 'Release',
    'CMAKE_POSITION_INDEPENDENT_CODE': 'ON',
    'CMAKE_EXPORT_COMPILE_COMMANDS': 'ON',
    'BUILD_SHARED_LIBS': 'OFF',
}
for option in ('ANIM_UTILS', 'CWEBP', 'DWEBP', 'GIF2WEBP', 'IMG2WEBP', 'VWEBP',
               'WEBPINFO', 'LIBWEBPMUX', 'WEBPMUX', 'EXTRAS'):
    options['WEBP_BUILD_'+option] = 'OFF'
sp.run([args.cmake, '-S', str(source), '-B', str(build), '-G', 'Ninja'] +
       [f'-D{key}={value}' for key, value in options.items()], check=True)
jobs = max(1, int(os.environ.get('CI_JOBS', os.environ.get('NIX_BUILD_CORES', '2'))))
sp.run([args.cmake, '--build', str(build), '--target', 'webp', 'webpdemux',
        '--parallel', str(jobs)], check=True)
for name in ('libwebp.a', 'libwebpdemux.a', 'libsharpyuv.a'):
    shutil.copyfile(build/name, output/name)
