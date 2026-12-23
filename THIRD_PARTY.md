# Attribution and source provenance

Ballpaper is based on the product and interaction design of **[skwd-wall by
liixini](https://github.com/liixini/skwd-wall)**. Its animated, image-led picker,
multiple layouts and integrated wallpaper/theming scope guide this project.
Reviewed reference: `v2`, revision `79fdbd6bc43084b38d4388280468c8f4d6f052cc`.
Ballpaper implements the application in C++; no skwd Rust runtime is included.
The Studio transition shaders and lighting asset are adapted as recorded below.
See the reference's
[licensing notes](https://github.com/liixini/skwd-wall/blob/79fdbd6bc43084b38d4388280468c8f4d6f052cc/LICENSING.md)
before reusing third-party resources.

## Studio transitions

`data/transitions/studio/` adapts **[skwd-paper](https://github.com/liixini/skwd-paper)**
revision `ab6d71d6abaeb0f519003c11ff968c9dc296ed11`, originally under
`crates/paper-shaders/src/effects/resources/studio/`:
`common.glsl`, `world.glsl`, `environment.glsl`, `sunlit_arcade.glsl`,
`slat_turn.glsl`, `photo_cutout.glsl`, and the unmodified `environment.rgba`.
Copyright (c) 2025–2026 liixini, MIT; `SKWD-LICENSE` retains the full notice.
The upstream Studio lighting resources also retain the three.js authors'
MIT notice in `THREE-LICENSE`. Both notices are installed with Ballpaper.

Ballpaper converts the shaders to GLES 2 syntax, replaces texture reads with the
shared wallpaper-fitting sampler, uses logical-pixel edge antialiasing for the
photo cutout, and adds exact endpoint/opacity handling. Shader strings are
embedded at build time; the packed lighting texture is installed beside the app.
Geometry, lighting and the neutral arcade palette follow the reference.
Ballpaper extends the slat rotation through the full expansion and adds cutout
shape controls. The `particle_*.glsl` shaders are original
Ballpaper effects. No wallpapers from the demonstration are bundled.

## Community workspace transitions

`data/transitions/community/` contains 17 retained `animation.workspaces` shaders
from the local `~/dev/community-umbriel-shaders` checkout, revision
`3ea82ac305f4b02d7a72ef6e67e6573d2ec91bcc`. The imported shaders are unchanged
except for Sand Collapse, whose three horizontal release bands were replaced
with a continuous release field to remove visible seams. `catalog.json` records
each source ID, contributor, timing and licence notices.
Copyright (c) 2026 Barrulus, WinterMyst and Noctalia as identified in the files,
all MIT. Each effect's original README and its referenced notices are retained
under `animation/` and `LICENSES/`, and installed with the shaders.

Ballpaper supplies the original full-scene sampling API using its outgoing and
incoming wallpaper textures, logical size, output scale, linear progress,
effect-specific direction, stable seed and transition-relative clock. Scene
samples outside the image return transparent, matching the workspace API.
Transporter's navigation sign is reversed so its Up/Down controls describe the
visible beam travel. VHS Ripple originally filters a sliding workspace pair;
Ballpaper now supplies an in-place blend before applying the distortion.
Selection transitions sample the selected image toward transparent instead of
a second wallpaper. Exact endpoints, premultiplied alpha and opacity are handled
by Ballpaper. The original full-screen Spinning slats shader is retained for
wallpaper changes; its picker expansion uses Ballpaper's own strip geometry.
Sources are embedded at build time. No Umbriel executable, compositor plugin,
configuration or runtime library is required.

## Native UI library

`vendor/noctalia-ui/` is a pinned copy of `lib/` from
[Noctalia](https://github.com/barrulus/noctalia), revision
`b988129e8af4fb0739aa468c9190952930ae97c9`.
Copyright (c) 2026 Noctalia Authors, MIT; see the adjacent `LICENSE`.
The library is compiled into Ballpaper; no installed Noctalia shell, sibling source
tree, service, configuration or IPC is used. The optional codec pack is disabled.
The vendored texture cache skips cancelled decode jobs, bounds worker/result
queues and unused texture bytes, and limits uploads per event-loop turn to keep
grid input responsive and release unused image memory. Ballpaper supplies its own decoder,
layer-shell implementation, identity, asset installation and event loop.

Bundled library assets include the Tabler icon font, with its own notice in
`assets/fonts/tabler-icons-license.txt`. The optional, currently uncompiled
Wuffs source retains its MIT and Apache-2.0 licence files in `third_party/wuffs/`.
Generated protocol code retains the notices in the protocol XML inputs.

## TOML configuration

The system-provided **toml++** library (MIT, Mark Gillard and contributors) parses
native Noctalia's merged configuration export for wallpaper favourites. It is a
system dependency, not vendored source. The Nix input supplies version 3.4.0;
native packages use their distribution's `tomlplusplus` development package.
Ballpaper implements the configuration/include merge needed for explicit offline theme imports.
Its generation library and built-in palettes are attributed below.

## Glass controls

The initial button treatment and background-opacity interaction were inspired by
`src/app/controls.hpp` in [NoTaker](https://github.com/barrulus/notaker), local
revision `2b9124161c8caaddb2dde8344bdc9745dba448a7`.
Copyright (c) 2026 barrulus, MIT; the full notice remains in `data/notaker-LICENSE`
and is installed with Ballpaper. The current framebuffer refraction/frosting shader
is implemented in Ballpaper. No NoTaker runtime or Rummage library is needed.

## Layer-shell protocol

`data/wlr-layer-shell-unstable-v1.xml` was copied from the local Umbriel
`protocols/` tree. It is the wlr layer-shell protocol, version 5, with copyright
and permissive notice retained in its header. The argument named `namespace`
was renamed to `namespace_` for C++ generated-header compatibility. Ballpaper binds
up to version 4; it does not use Umbriel compositor code.

`data/wlr-screencopy-unstable-v1.xml` is the wlroots screen capture protocol,
copyright © 2018 Simon Ser and © 2019 Andri Yngvason, MIT. Its full licence is
retained in the XML and installed with Ballpaper's licence notices.

`tests/wlr-virtual-pointer-unstable-v1.xml` also comes from the local Umbriel
protocols tree, with its original permissive notice intact. It is used only by
the isolated input test driver, which is not installed with Ballpaper.

## System libraries and optional helpers

Wayland, EGL/GLES, Cairo, Pango, FreeType, HarfBuzz, Fontconfig, GLib/GIO,
xkbcommon, stb, libpng, libjpeg-turbo and nlohmann/json retain their respective upstream
licences. Neither Qt nor the GTK widget toolkit is a Ballpaper dependency.
**[Hellwal by danihek](https://github.com/danihek/hellwal)** (MIT) is the external
C colour-generation/template helper. It is packaged as a separate executable;
its source is not copied or linked into Ballpaper. It remains an optional backend;
the default native generator does not invoke it.

Video playback links **[FFmpeg](https://ffmpeg.org/)** libraries (avformat,
avcodec, avutil, swscale and swresample) and **[PulseAudio](https://www.freedesktop.org/wiki/Software/PulseAudio/)**.
FFmpeg's applicable licence depends on its build configuration; see the linked
package's licence and [FFmpeg's licensing documentation](https://ffmpeg.org/legal.html).
PulseAudio's client library is LGPL-2.1-or-later. FFmpeg tools also supply video
thumbnails. **[yt-dlp](https://github.com/yt-dlp/yt-dlp)** is a separate executable
for YouTube discovery and downloads. Nix pins package versions through `flake.lock`.
Wallhaven API results and downloaded artwork have their own authors and rights;
source URLs are retained beside downloads. libcurl supplies HTTPS transport.

## Background-effect protocol

Client bindings for `ext-background-effect-v1` are generated from the installed
`wayland-protocols` (1.47 or newer) XML during the build. The generated files retain
its MIT license and copyright notices. This is an optional runtime protocol; no
compositor source or runtime library is linked into Ballpaper.

## Native-package build compatibility

`vendor/compat/stb/stb_image_resize2.h` is the unmodified header from
[nothings/stb](https://github.com/nothings/stb), revision
`f1c79c02822848a9bed4315b12c8c8f3761e1296` (the same revision pinned by Nix).
It is used only when the system's stb package lacks this header. The chosen MIT
notice is retained in `vendor/compat/stb-LICENSE` and installed with Ballpaper.
The vendored UI's Meson file accepts this additional include directory.

`data/ext-background-effect-v1.xml` is the unmodified protocol from
wayland-protocols 1.50, used only when the installed protocol package lacks it.
Its notice is retained in `data/ext-background-effect-LICENSE`. This supplies
build-time protocol definitions; runtime blur still depends on the compositor.

## Optional online providers

Bing Daily and YouTube results retain source attribution in download sidecars.
No provider wallpapers or videos are bundled. YouTube discovery/download uses
the separately installed [yt-dlp](https://github.com/yt-dlp/yt-dlp) executable;
no yt-dlp source is copied into Ballpaper. Weather conditions use the
[Open-Meteo forecast API](https://open-meteo.com/), attributed in the native
location controls. Network providers are optional.

## Native colour generation

`vendor/noctalia-theme/` extracts generation, fixed palettes and required image
preprocessing from [Noctalia](https://github.com/noctalia-dev/noctalia/tree/e5c771ee5f3956628a093ed2b9e2f89224aded33/src/theme),
revision `e5c771ee5f3956628a093ed2b9e2f89224aded33`, MIT, Noctalia Authors.
The UI conversion, logging, shell, IPC and configuration services are excluded.
The manifest records original source hashes and local adaptations.

The required C++ subset of Google's **Material Color Utilities** is retained
from that revision's `third_party/material_color_utilities`, Apache-2.0
(`material-color-utilities/LICENSE`). Unused schemes and helpers are omitted.
The dedicated raster decoder uses the pinned **Wuffs v0.4** source, dual MIT /
Apache-2.0 (`wuffs/LICENSE-MIT`, `wuffs/LICENSE-APACHE`), and system libwebp.
Straight RGBA decode, EXIF orientation and Noctalia's 112×112 triangle/box
preprocessing are retained. Input limits are 128 MiB and 64 megapixels.

All these notices are installed with the application. The generated synthetic
image fixtures under `tests/fixtures/themes/` are part of Ballpaper's MIT tests.

## Bundled WebP codec

Ballpaper statically links libwebp 1.6.0 (Google Inc. and contributors, BSD-3-Clause)
with Weegs’s decode/scaling optimisation and a patch to widen operands before
multiplication. The unmodified upstream source archive and both patches are
retained in `subprojects/packagefiles/`. The source URL, digests
and update instructions are in `vendor/webp/README.md`. The complete upstream
COPYING and PATENTS notices are installed as `libwebp-COPYING` and `libwebp-PATENTS`.
The codec is private to Ballpaper; no system libwebp files are installed or replaced.
