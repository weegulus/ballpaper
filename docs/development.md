# Development and testing

## Build from source

```sh
git clone https://github.com/weegulus/ballpaper.git
cd ballpaper
nix develop path:.
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
```

The project uses C++23 and Meson. The native UI library is vendored; no sibling
checkout is required. `nix/package.nix` lists the build dependencies. Runtime
helpers and their licences are described in [THIRD_PARTY.md](../THIRD_PARTY.md).

`wallpaper-portal` tests both portal directions on a private D-Bus bus, including
file-descriptor transfer, URI decoding, cancellation, errors, sender validation,
alternate request handles and target forwarding. `nix develop path:.#ci --command
python3 tests/wallpaper_portal_ui.py` checks the native preview, both desktop
outputs, cancellation, picker menu and persisted imports in a private Wayland
session. Its test frontend forwards to the real Ballpaper backend; it does not
reconfigure or contact the user's session portal.
Set `BALLPAPER_TEST_PORTAL` to an installed `xdg-desktop-portal` executable to test
the real frontend and D-Bus activation instead; a private test-only Access backend
grants permission while the real Ballpaper preview still requires confirmation.

`background-targets` tests independent PNG exports, saved image adjustments,
optional refresh arguments and cache snapshots, failure preservation,
cancellation, malformed inputs, stable paths and the publisher's ownership,
symlink and destination checks without root. `nix develop path:.#ci --command
python3 tests/background_targets_ui.py` loads the exported images in real ReGreet
and swaylock under private headless Sway: it checks greeter background pixels and
locker readiness, with no Noctalia, Umbriel or real login session. The portal UI
test also covers disabled targets, lock-only requests and combined requests.

`tests/background_publish_cli.py /path/to/installed/ballpaperctl` checks that
preparing a login image never launches authentication and returns the same
one-time permission command across later preparations. Run it
outside Nix's build user namespace to exercise system ownership validation.
With `BALLPAPER_TEST_BIN` pointing to the installed package's `bin` directory,
`tests/background_publish_ui.py` checks explicit consumer selection, complete
Noctalia lock instructions, native versus explicitly chosen NixOS greeter
instructions, and the one-time permission command. It checks that copying setup
text does not configure external programs or launch authentication. A private
logind fixture drives a lock and unlock cycle. The test also reserves separate
buckets, checks the login rule confirmation and verifies that desktop timers
leave the lock image alone. These tests refuse to run the public publication
path after live setup. Unit tests exercise repeated unprivileged publication
and directory safety in private temporary paths.

## Check an installed package

```sh
nix flake check path:. --print-build-logs
nix build path:.
nix develop path:.#ci --command bash scripts/ci/integration.sh
```

The Nix derivation runs the Meson test suites. Flake checks also verify the
installed command wrappers, helper and desktop entry, and ensure the old
`papers`, `papersd` and `papersctl` aliases are absent.
The integration runner uses the installed package under a private headless Sway
session, with synthetic media and isolated configuration. It checks image pixels,
two outputs, rotation/scaling, video controls, restart recovery, palette export,
clipboard input and the picker. It never connects to your live desktop.

The CI shell selects software Mesa and a known font configuration so the same
test can run on GitHub-hosted Linux runners. It does not test hardware acceleration.
`nix develop --command python3 tests/libraries.py` checks layout selection, visual
placement, effect library membership, bad shader rejection, import persistence
and actual desktop rendering of an imported shader.

`nix develop --command python3 tests/fan_aim.py` checks arbitrary fan aiming from
a corner, the rendered layer, persistence and compact controls.
`nix develop --command python3 tests/globe_picker.py` checks globe panning, zoom,
selection, whole facing tiles and a 5,000-image library in private headless Sway.
`nix develop --command meson test -C build --benchmark globe-geometry --verbose`
reports CPU layout and mesh generation times for 500, 5,000 and 10,000 images.
These timings exclude thumbnail decoding and GPU rendering.
`nix develop --command python3 tests/border_colours.py` checks visual colour
selection, theme checkboxes for all layouts, cancellation and live theme borders.

`nix develop --command python3 tests/usability.py` checks persistent navigation,
scroll clipping, wheel/touchpad input, scrollbar dragging and fixed footer actions
at 720×540, then captures larger layouts. The other tests and manual compositor
checks are listed in the
[complete reference](../README.md#validation-and-remaining-work).

`nix develop --command python3 tests/image_adjustments_ui.py` checks image-preview
pixels, original comparison, automatic matching, save/reset/revert, desktop
rendering, reopening and compact controls. `tests/theme_follow.py` covers saved
Noctalia favourites with an isolated helper; `tests/noctalia_theme.py` also verifies
the real native Noctalia config export and palette selection when installed.
`nix develop --command python3 tests/workspace_removal_ui.py` checks removing stale
named and unnamed workspace assignments, compact controls and persistence while
retaining current workspace assignments, buckets and wallpaper files.

`nix develop .#ci --command python3 tests/bucket_folders.py` checks native folder
selection, persistence, overlapping sources, changes to nested wallpapers during
rotation, compact layouts and unlinking folders without deleting files.

`nix develop .#ci --command python3 tests/picker_outputs.py` verifies that the layer
picker applies to all monitors by default, respects an explicit `--output`, and
leaves both wallpapers unchanged on cancellation. It checks daemon state and
rendered pixels on two headless displays for Slices and Wall.

`nix develop .#ci --command python3 tests/shared_schedule.py` checks the Automation
switch, shared shuffle and random timing on two monitors, restart persistence,
manual choices, pause/stop/resume, independent mode and compact controls.

## Measuring lock screen exports

Compare two Meson release builds with the same compiler, inputs and saved
settings. Give the test a temporary home and private XDG configuration, cache,
state and runtime directories. Use `ballpaperctl backgrounds export lockscreen FILE`
to measure the export without running a wallpaper hook or refreshing a locker.
The command replaces the lock screen PNG in the selected state directory.

Run `meson test -C build background-exports background-targets` to check
damaged PNG streams, the large-image compression fallback, competing CLI
commands and rapid wallpaper changes. The large-image test generates an
8000 × 6000 image with identical rows that Sub filtering compresses poorly.

For a direct copy, compare the exported bytes with an unadjusted static PNG.
For a full export, save the following TOML with
`ballpaperctl image effects FILE edits.toml` in the test environment.

```toml
hue = 37
saturation = 118
brightness = 93
contrast = 107
effects = [{kind="warm",amount=22},{kind="vignette",amount=35}]
```

The table shows median elapsed time and output size for adjusted PNGs on
an Intel Core i5-12450H with GCC 16.2.1, `-O3`, libpng 1.6.58 and zlib-ng
in compatibility mode. Green and Galaxy are PNG inputs prepared from
`CachyOS_GreenSpace.png` and `cachygalaxy99.jpg`. Each build ran once to warm
up and five times in alternating order on the same CPU core. Timing includes
startup, decoding, adjustments, encoding, `fsync` and atomic publication.

| Input | stb time | libpng time | stb size | libpng size |
| --- | ---: | ---: | ---: | ---: |
| Green 1920×1080 | 819 ms | 366 ms | 3.15 MiB | 2.05 MiB |
| Green 3840×2160 | 2600 ms | 1353 ms | 9.94 MiB | 6.42 MiB |
| Galaxy 1920×1080 | 766 ms | 367 ms | 6.44 MiB | 3.75 MiB |
| Galaxy 3840×2160 | 3783 ms | 1649 ms | 26.30 MiB | 16.13 MiB |

Compare dimensions and every decoded RGBA byte outside the timed interval.
All four adjusted outputs matched the stb reference and differed from their
originals. Results vary with image content and the compression library.
Level 0 encoded faster but used 23.74 MiB for each opaque 4K image. Level 1
with the Sub filter and run-length encoding kept the files smaller across
these inputs and a solid-colour control.

## Composable picker effects

```sh
nix develop --command python3 tests/selection_composition.py
nix develop --command python3 tests/selection_composition.py --slats
nix develop .#ci --command python3 tests/studio_effects.py
nix develop .#ci --command env BALLPAPER_TEST_RENDERER=pixman python3 tests/transitions.py --studio --desktop-only
nix develop --command python3 tests/picker_handoff.py
nix develop --command python3 tests/effect_picker_ui.py
nix develop --command python3 tests/picker_departure.py
nix develop --command python3 tests/transitions.py --community
```

These tests use isolated headless Sway sessions. The Studio frame check verifies exact endpoints,
late slat rotation, cutout shapes and side counts, particle colour transfer and
storm coverage across the page during the image exchange
at deterministic timestamps in landscape and portrait frames. The composition
test covers all eight picker shapes, legacy transition migration, the Studio slats
geometry and lighting, independent departure/expansion timing, fullscreen hold,
window reveal, cancellation and failed installation. The UI test assigns both
picker roles through the shared library, checks persistence and captures the
preview and compact layout. The handoff test verifies that the selected image
stays visible through installation and reveal.

The Studio frame/UI check uses a private Pixman compositor with the application
still rendering through software OpenGL. `BALLPAPER_TEST_RENDERER=pixman` selects
the same compositor fallback for the desktop transition check on machines where
headless Sway cannot initialise its own GLES renderer. `--desktop-only` separates
rotation checks from the older preview UI sequence; `studio_effects.py` covers
the current cutout controls, save/reopen and compact editor.

`tests/app_behavior.py` checks windowed startup, concurrent launches, activation
of the existing window, settings forwarding, recovery after a crash, and visible
Library transitions with an independent layer picker.
`tests/reveal_settings.py` selects a Library effect through the UI, checks its
rendered animation against a different scheduled effect, and verifies independent
settings, all eight views, compact controls and persistence after relaunch.

`wallhaven-test` uses an injected API transport and downloader to cover filters,
collection URLs, rating enforcement, paged random seeds, TOML persistence,
credential rejection, source deduplication, refresh, offline retention, cache
expiry, bucket download destinations, keeping images without overwriting files,
and replacing source filters. It
also checks that an unavailable keyring fails without writing a key to disk.
`tests/wallhaven_ui.py` checks the native Search/Saved/Collections/Account pages,
masked input and linking through the existing bucket chooser at normal and
compact sizes, with network access disabled. Run it against a build containing
`pointer-test-driver`; installed-app tests can stage that test helper alongside
the app. `tests/wallhaven_storage_ui.py` rotates a cached source offline, verifies
that rotation creates no permanent downloads, and saves images through Favourite,
Download and the native global/bucket folder choosers.
`tests/current_wallpaper_ui.py` checks two displays with independent destination
folders, current-image CLI actions, ambiguous-output rejection, compact previews,
actions against a captured image after a wallpaper change, and right-click menu
selection and dismissal. `current-wallpaper-actions` covers assignment selection,
pending/stopped outputs and keeping cached versus local files. The optional
`tests/integration.py --online` verifies real public search
and download; private collection access requires a real account and keyring.
`tests/wallhaven_ui.py --public-collections` checks real public collection
browsing and Details. `tests/wallhaven_keyring.py PATH_TO_WALLHAVEN_TEST` exercises
store, lookup and deletion in a disposable GNOME keyring on a private D-Bus bus;
it never connects to the user's real keyring.
`tests/foreground_transition.py` checks that command-line choices bypass saved swap
effects and leave application windows visible. `tests/background_rotation.py`
checks that automatic rotation still animates behind windows. `tests/transitions.py`
exercises the effect catalogue through the rotation path and in-app previews.
Artifacts and logs are written under the temporary directory printed by each test.

Spinning slats uses the existing Studio shader with the selected image on both
faces and transparency between slats. Do not add reduced imitations of existing
effects for new roles. Wallpaper swap shaders are not picker transitions.

`tests/schedule_ui.py` verifies Automation effect controls, hours/minutes/seconds editing,
keyboard navigation, random ranges, invalid-duration rejection, enable/disable retention
and compact editing.
`tests/automation_ui.py` verifies the Automation tabs, live pause state, guided rule
editing, delete confirmation, and the unsaved changes dialog for rules and App Settings,
including window close requests.
`tests/picker_styles_ui.py` verifies switching and customising picker styles, dragging
the preview, per-setting resets, the animation preview and the unsaved changes dialog.
`tests/random_schedule.py` verifies persisted random waits across service restarts,
actual timed swaps and disabling rotation. Bucket unit tests cover legacy fixed
intervals, range validation and sampling once per cycle.

## Website and workflow checks

```sh
bash scripts/ci/website.sh
nix develop path:.#ci --command bash scripts/ci/policy.sh
```

The website gate downloads a checksum-pinned Hugo build, treats warnings as
errors, and checks generated links, anchors, assets, search entries and domain
configuration. It uses Linux x86-64; interactive Hugo previews can run on other
platforms with the same Hugo version.

CI validates pull requests and main pushes, with a weekly scheduled run. A single
`Required checks` result collects the website, workflow/secret scan, both native
Nix builds and CodeQL analysis for C/C++ and Actions. Only main
publishes Pages or pushes successful packages to Cachix. The website may deploy
independently of application build failures.

After uploading results, the C/C++ job fails if CodeQL reports
`cpp/integer-multiplication-cast-to-long` anywhere in the build, including tests
and bundled libraries. Widen an operand before the first multiplication. For
example, with validated dimensions use `static_cast<std::size_t>(width) * height`.
To check a local CodeQL scan, run `python3 scripts/ci/check-products.py DIR`
with the directory containing the C/C++ SARIF report. A missing report or
missing query also fails the check.

Read [CONTRIBUTING.md](../CONTRIBUTING.md) before submitting changes. Maintainers
can find the one-time service setup in [INFRASTRUCTURE.md](../docs/INFRASTRUCTURE.md).

## Native package CI

`packaging/targets.json` defines the five distro images and direct-download
filenames. Base images are pinned by digest; distro repositories still receive
updates. The website reads this same catalogue. Recipes live in `packaging/`.

From a clean, committed checkout with Docker running:

```sh
bash scripts/ci/native.sh debian13 /tmp/ballpaper-debian-package
# Other targets: ubuntu2604, fedora45, arch, cachyos
```

Use a new, empty output directory. The source exporter records the commit,
commit timestamp and archive checksum. Each job builds that archive, runs all
Meson unit tests, installs in a fresh container, checks installed commands and
assets, and renders a wallpaper plus an app window under headless Sway. Native
builds require no Nix installation. Helper-dependent video and palette generation
remain optional in these packages.

Arch and CachyOS downloads explicitly target baseline x86-64 instead of inheriting
the builder's `-march=native`. Their install check also launches the three public
commands under QEMU's no-AVX Nehalem CPU model, so a modern CI host cannot hide an
accidental AVX-512 requirement. Compiler commands and the CPU-check result are
retained with the package artifacts.

After every CI gate passes, the workflow verifies that all five package artifacts
match the same source, then publishes the rolling `development` prerelease on
trusted main. Stable asset names back `/downloads/`; checksums are uploaded last.
Publication is serialized, and older runs cannot overwrite newer snapshots.
Pull requests build and validate packages but cannot publish them.

## Buckets and Umbriel workspace rotation

```sh
nix develop --command python3 tests/bucket_ui.py
nix develop --command python3 tests/controls_ui.py
nix develop --command python3 tests/background_rotation.py
nix develop --command python3 tests/workspace_arrival.py --umbriel /path/to/current/umbriel
nix develop --command python3 tests/bucket_rotation.py --umbriel /path/to/current/umbriel
```

The UI checks exercise visible multi-selection, overlapping membership, separate
bucket/workspace/schedule pages, sliders, dropdowns, preview modes and compact
layouts. The background-rotation pixel test verifies that timed effects animate
on the desktop while opaque application pixels stay unchanged, and that disabling
the schedule stops further changes. The workspace-arrival test checks a short,
uniform background fade with opaque application pixels untouched, even when a long
slide is configured for wallpaper changes. The native-file-chooser unit test uses an isolated D-Bus portal to check
file/folder requests, cancellation, errors and shutdown. The Umbriel check owns an isolated two-output compositor;
it covers catch-all rotation, pause/resume, fixed and bucket assignments, global
numeric names, stable IDs across output moves, daemon restart, layer filtering,
empty-bucket recovery and stop semantics. Use a current Umbriel build exposing
`ws-*` identities and global workspace names. Neither test changes your desktop.

For the older-service regression, run:

```sh
nix develop --command python3 tests/workspace_ui.py --umbriel /path/to/umbriel --legacy-daemon /path/to/older/ballpaperd
```

This isolated test covers three unnamed workspaces, socket discovery without
desktop environment hints, assignments while the service is outdated, and an
explicit service restart that preserves the current wallpaper and applies saved
workspace assignments. It also saves the workspace fade through the slider.
The workspace-arrival pixel test checks the default fade, a custom duration and
instant mode; the bucket tests cover independent picker styles and workspace
overrides. Presentation-setting edits must not reset rotation timers.

TOML migration tests cover every preference family, backups, malformed input,
concurrent startup and TOML precedence. Schedule tests cover random pools, hidden
and imported effects, missing imports and Library independence. Run the desktop
control and shared-output check with:

```sh
nix develop .#ci --command python3 tests/schedule_effects.py
```

## Image memory lifecycle

`nix develop path:.#ci --command python3 tests/memory_lifecycle.py` measures
private memory (USS) while cycling 4K images, leaving the Library, and repeatedly
opening and closing the layer picker. It uses a private compositor and writes
`memory.json` to the reported artifact directory. Set `BALLPAPER_TEST_BIN` to
the build directory to test another build. `BALLPAPER_MEMORY_BASELINE=1` skips
the new allocator-retention limit when comparing an older installed version.

The unused texture cache has a 32 MiB budget, completed decode work is bounded,
and hidden galleries release their previews. On glibc, large transient buffers
remain separately mapped so repeated image decoding does not grow worker arenas;
free heap pages are reclaimed after image loading settles. GPU/driver memory and
active wallpaper surfaces remain separate from this cache budget.

## Globe picker prototype

Globe is the experimental ninth picker layout. Build and run it from the source
checkout without replacing the installed application:

```sh
nix develop .#ci --command meson setup build
nix develop .#ci --command meson compile -C build
./build/ballpaper --layer --view globe --directory /path/to/wallpapers
nix develop .#ci --command python3 tests/globe_picker.py
```

The geometry tests cover longitude seams, front-surface picking, pole crossings,
rotation stability, single-image pole caps, hidden-side orientation and fullscreen
expansion. The isolated Sway check covers all
four arrow directions, dragging without applying, cancellation, click/Enter
selection, pole-cap pixels and picking, upright arrival after a vertical half-turn,
and the windowed gallery. It writes screenshots to its printed artifact
folder. These are software-rendered checks; hardware compositor validation remains
separate.
