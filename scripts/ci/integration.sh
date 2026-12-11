#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export BALLPAPER_TEST_BIN
BALLPAPER_TEST_BIN=$(realpath "${1:-result/bin}")
# The test owns a private headless Sway session and private XDG directories.
# Test the installed wrappers/assets; do not fall back to a developer's build/.
unset BALLPAPER_LIBRARY_ASSETS_DIR
python3 tests/integration.py
python3 tests/app_behavior.py
