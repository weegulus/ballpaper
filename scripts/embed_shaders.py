#!/usr/bin/env python3
"""Embed our attributed shader sources so runtime compilation needs no source tree."""
from pathlib import Path
import sys

output = Path(sys.argv[1])
namespace = 'community' if output.stem == 'community_shaders' else 'studio'
parts = [f'#pragma once\n#include <string_view>\n#include <array>\n#include <utility>\nnamespace ballpaper::{namespace} {{\n']
sources = list(map(Path, sys.argv[2:]))
for source in sources:
    text = source.read_text()
    if ')BALLPAPER_SHADER"' in text:
        raise ValueError('Shader contains the raw-string delimiter')
    identifier = source.stem.replace('-', '_')
    parts.append(f'inline constexpr std::string_view {identifier} = R"BALLPAPER_SHADER({text})BALLPAPER_SHADER";\n')
if namespace == 'community':
    parts.append('inline constexpr std::array sources{\n')
    for source in sources:
        identifier = source.stem.replace('-', '_')
        parts.append(f'  std::pair<std::string_view,std::string_view>{{"{source.stem}", {identifier}}},\n')
    parts.append('};\n')
parts.append('}\n')
output.write_text(''.join(parts))
