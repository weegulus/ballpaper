# Private WebP codec

All Ballpaper builds use the same patched, statically linked libwebp. No shared
library or public WebP headers are installed. Linker visibility keeps these symbols
private even when FFmpeg brings in a separate system libwebp.

- Upstream: https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz
- Archive SHA-256: `e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564`
- `libwebp-decode-speed.patch` from Weegs's Ballpaper commit `e2e1964cc2b4f7ee4f5fd524149735109d168103`, unchanged.
  SHA-256 `6f7f344c8d71639667534e019b35118aa4bebde50939bc87ca3226b87689fb24`
- `libwebp-wide-products.patch` is a local fix for CodeQL alerts 9–24. It widens
  operands before multiplying sizes, allocation counts and encoder scores.
  SHA-256 `bf3f96311e84c84f491a3d16fe8cdf1400655b25b91658219f234ba4d76f9503`
- Licence: BSD-3-Clause; retain and install the complete COPYING and PATENTS notices.

`subprojects/libwebp.wrap` verifies the offline archive in `packagefiles` and
applies both patches before CMake configuration. A small Meson overlay invokes the
upstream CMake build directly, preserving its per-source SIMD compiler flags;
the CMake target importer must not be used because it merges those flags. `meson.build` here exposes the static
libraries through Meson's dependency overrides, including the optional UI codec
pack. Nix, Debian, RPM and Arch builds use `--wrap-mode=nodownload`. CMake and patch
are build tools, not application runtime dependencies.

The distribution's libwebp development package is used only for the independent
`webp-pixels-reference` test executable. `webp-pixel-equivalence` compares separate
processes for opaque/alpha, lossy/lossless and odd-sized images at multiple scales.
The optional sample-directory argument to `tests/webp_equivalence.py` extends that
comparison to an external collection. `scripts/ci/check-webp.py` checks installed
executables for direct system-WebP dependencies and leaked dynamic WebP symbols;
transitive dependencies through FFmpeg are allowed.

When updating libwebp, replace the archive and its digest together, rebase/review
both patches, refresh these notices and provenance, and rebuild from a fresh build
directory and extracted subproject. Review upstream fixes regularly: a system
libwebp update does not update this private copy. Do not silently discard either patch
when the version changes. Run pixel comparisons, the Meson suite, package clean
installation checks, and before/after thumbnail benchmarks before publishing.
