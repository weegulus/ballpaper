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
Geometry, sequencing, easing, lighting and the neutral arcade palette follow
the reference. No wallpapers from the demonstration are bundled.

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
The vendored texture cache skips cancelled decode jobs and limits uploads per
event-loop turn to keep grid input responsive. Ballpaper supplies its own decoder,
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
No Noctalia configuration parser or theme assets are copied into Ballpaper.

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

`tests/wlr-virtual-pointer-unstable-v1.xml` also comes from the local Umbriel
protocols tree, with its original permissive notice intact. It is used only by
the isolated input test driver, which is not installed with Ballpaper.

## System libraries and optional helpers

Wayland, EGL/GLES, Cairo, Pango, FreeType, HarfBuzz, Fontconfig, GLib/GIO,
xkbcommon, stb, libwebp and nlohmann/json retain their respective upstream
licences. Neither Qt nor the GTK widget toolkit is a Ballpaper dependency.
**[Hellwal by danihek](https://github.com/danihek/hellwal)** (MIT) is the external
C colour-generation/template helper. It is packaged as a separate executable;
its source is not copied or linked into Ballpaper. It replaces Matugen in the
default runtime dependencies.

Video playback uses **[mpvpaper by GhostNaN](https://github.com/GhostNaN/mpvpaper)**
(GPL-3.0), distributed as a separate executable and controlled over mpv's JSON
IPC. FFmpeg supplies video thumbnails. Neither helper's source is copied or
linked into Ballpaper. Nix pins their package versions through `flake.lock`.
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
