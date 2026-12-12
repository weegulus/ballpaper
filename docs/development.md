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

`nix develop .#ci --command python3 tests/shared_schedule.py` checks the Schedule
switch, shared shuffle and random timing on two monitors, restart persistence,
manual choices, pause/stop/resume, independent mode and compact controls.

## Composable picker effects

```sh
nix develop --command python3 tests/selection_composition.py
nix develop --command python3 tests/selection_composition.py --slats
nix develop --command python3 tests/picker_handoff.py
nix develop --command python3 tests/effect_picker_ui.py
nix develop --command python3 tests/picker_departure.py
nix develop --command python3 tests/transitions.py --community
```

These tests use isolated headless Sway sessions. The composition test exercises
all eight picker shapes, legacy transition migration, the original Studio slats
geometry and lighting, independent departure/expansion timing, fullscreen hold,
window reveal, cancellation and failed installation. The UI test assigns both
picker roles through the shared library, checks persistence and captures the
preview and compact layout. The handoff test verifies that the selected image
stays visible through installation and reveal.

`tests/app_behavior.py` checks windowed startup, concurrent launches, activation
of the existing window, settings forwarding, recovery after a crash, and visible
Library transitions with an independent layer picker.
`tests/reveal_settings.py` selects a Library effect through the UI, checks its
rendered animation against a different scheduled effect, and verifies independent
settings, all eight views, compact controls and persistence after relaunch.

`wallhaven-test` uses an injected API transport and downloader to cover filters,
collection URLs, rating enforcement, paged random seeds, TOML persistence,
credential rejection, source deduplication, refresh and offline retention. It
also checks that an unavailable keyring fails without writing a key to disk.
`tests/wallhaven_ui.py` checks the native Search/Saved/Collections/Account pages,
masked input and linking through the existing bucket chooser at normal and
compact sizes, with network access disabled. Run it against a build containing
`pointer-test-driver`; installed-app tests can stage that test helper alongside
the app. The optional `tests/integration.py --online` verifies real public search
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

`tests/schedule_ui.py` verifies Schedule effect controls, mixed durations, random
ranges, invalid-range rejection, enable/disable retention and compact editing.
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
