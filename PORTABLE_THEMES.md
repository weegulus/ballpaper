# Portable desktop themes

Ballpaper generates, stores, edits and previews themes without Noctalia or Hellwal.
Its default generator is a bundled native C++ library extracted from Noctalia
`e5c771ee5f3956628a093ed2b9e2f89224aded33`. Generation uses no CLI, IPC, network or
running shell. The ten schemes are **m3-tonal-spot**, **m3-content**,
**m3-fruit-salad**, **m3-rainbow**, **m3-monochrome**, **vibrant**, **faithful**,
**soft**, **dysfunctional** and **muted**. Hellwal remains available through the
**comfort**, **classic**, **neon** and **monochrome** choices.

## Using the editor

Open **Colours → Palette → Desktop**. The source summary identifies wallpaper-generated,
built-in, community and custom colours. New native themes record the image used to
sample their colours separately from the wallpaper association: binding another
wallpaper does not rewrite their origin. Older themes without that information
say that the original image was not recorded.

**Choose colours** presents actual desktop colour previews under **Wallpaper**,
**Built-in themes** and **Saved themes**. Wallpaper styles use descriptive names
such as Balanced, True to wallpaper and Soft colours. Previews are generated in
the background with the bundled engine. Optional Hellwal generation is below the
native styles. Built-in and saved themes use the selected wallpaper only as a
backdrop; it does not determine their colours.

**Desktop** shows overlapping application windows, a panel, widgets, notification,
error state and a terminal with all 16 ANSI colours. Click a component to select
its colour role. The second role menu exposes its foreground, background and
border choices; the first menu lists every role with readable names. The inspector
also shows the exact token, original hex value, and whether the current colour is
original, adjusted or a manual override. On narrow windows, clicking a component
opens the inspector; **Desktop preview** takes you back.

The divider shows the actual saved dark variant on the left and light variant
on the right. It does not blend colours. **Edit dark / Edit light** selects the
variant being edited independently of the divider and application policy.

Use **Pick colour** to choose a swatch, or type a hex value (`#RRGGBB` or
`#RRGGBBAA`) and press Enter. **Reset selected colour** removes the override
and role adjustment. Existing group and palette adjustments still apply.
**Text contrast** compares the selected colour with another role and offers to
adjust the selected colour when the ratio falls below 4.5 to 1.
**Undo / Redo** or Ctrl+Z / Ctrl+Y restore complete drafts, including both
variants, with up to 64 in-memory states. Scheme changes retain adjustments and
overrides for the same wallpaper. Loading another theme is also undoable.

The contrast inspector calculates the selected foreground against the chosen
background using linear-sRGB relative luminance, compositing foreground alpha.
**Adjust selected colour to reach 4.5 : 1** moves the colour towards black or white.
It can make the role opaque. Import, generation and manual hex entry never run
this adjustment automatically.

**Save theme / Save changes** stores the draft. **Import / save** saves named
themes and associates a theme with the selected wallpaper. Applying a
wallpaper restores its association in the daemon, even when the editor is closed
and automatic generation is disabled. An unsaved draft does not replace shared
state until saved. **Automatic colours** controls application separately: Ballpaper,
Noctalia and/or Hellwal templates. The default target is Ballpaper; automatic
generation is off until **Match every wallpaper** is selected.

The light/dark setting under **Automatic colours → More options…** is dark, light or auto. Ballpaper's auto
policy uses local time: light from 07:00 through 18:59, dark otherwise. The daemon
re-evaluates it every 30 seconds. Noctalia export preserves `auto`, letting
Noctalia use its own automatic-mode rules. Preview selection does not change it.

## One-time Noctalia import

Use **Import / save → Import from Noctalia**, **Choose folder…**
or **Choose bundle…**. No running Noctalia process is needed. Imports become
Ballpaper-owned copies; this is not automatic or bidirectional synchronisation.

```sh
ballpaperctl colors import-noctalia
ballpaperctl colors import-noctalia /path/to/noctalia/config --state /path/to/noctalia/state
ballpaperctl colors import-noctalia /path/to/export-directory
ballpaperctl colors import-noctalia /path/to/noctalia-export.toml
ballpaperctl colors import-noctalia /path/to/ballpaper-themes.json
ballpaperctl colors import-noctalia /path/to/custom-palette.json
ballpaperctl colors import-noctalia /path/to/bundle --relocate /old/wallpapers /new/wallpapers
ballpaperctl colors associations
ballpaperctl colors relocate /old/wallpapers /new/wallpapers
```

Installation discovery honours `NOCTALIA_CONFIG_HOME` / `NOCTALIA_STATE_HOME`,
then the corresponding XDG directories, then the usual HOME defaults. These are
base directories; `noctalia` is appended. Configuration resolution loads system
XDG directories in reverse priority, then user configuration, then state
`settings.toml`. Within each directory, TOML roots are sorted; includes load before
the containing file, relative includes resolve against that file, and explicit
`include.autoload = false` roots suppress other roots. Nested tables merge and
arrays replace. Exported `config_sources` and `state_settings.content` are also
supported. An include absent from an exported bundle is reported, not fetched
from an unrelated local installation.

Built-in, community, custom and wallpaper-generated favourites retain their
source identity, variants and mode policy. Available custom/community palette
assets are copied into the named library even when unassociated. Built-ins are
bundled and always available. Wallpaper schemes are generated locally. Source
pure-black/high-contrast/standard-terminal parameters remain separate from the
original colours. Plain favourites remain favourites without an invented theme.

Repeated imports reuse copies; distinct themes with colliding names receive
`(import N)` suffixes. Existing wallpaper associations win over incoming ones,
with a conflict report. Missing wallpapers and unavailable palettes remain in
`theme-associations.json`, including unresolved source references. Original
portable paths (`~`, `$NAME`, `${NAME}`) are preserved alongside resolved paths.
Relocation updates the current/export path while retaining the original source
path, and refuses destination collisions before moving associations.

CLI imports print the full report. UI imports show issues in the Import / save page
and save `theme-import-report.json` in Ballpaper's configuration directory. The
summary distinguishes new/updated associations from themes already imported.
Wallpaper files themselves are not copied. A missing community asset must be
provided before a fresh import can resolve it; import does not download it.

## Export and application

```sh
ballpaperctl colors export-noctalia /path/to/new-bundle
ballpaperctl colors apply ballpaper
ballpaperctl colors apply noctalia
ballpaperctl colors apply hellwal
ballpaperctl colors targets ballpaper hellwal
ballpaperctl colors follow on
ballpaperctl colors style m3-content
```

Export writes `ballpaper-themes.json` with resolved themes, names and associations,
plus a Noctalia `config/ballpaper.toml` fragment, `config/palettes/*.json` and any
required `state/community-palettes/*.json`. Copy these into the matching Noctalia
config/state locations when ready to use them. Existing destination favourites
and palette files are retained on conflict. Existing state favourites are merged
because state has final precedence. Unrelated configuration is not copied into
the bundle. Named themes are exported even without a wallpaper association.

Unedited built-in/community/custom/generated associations retain their original
source when it can reproduce the theme. Edited themes and transformed imports
become custom exports. Every export also carries a namespaced Ballpaper document
for exact re-import, including originals and editing layers.

**Noctalia compatibility limit:** its current version-2 custom palette parser
accepts 15 fixed shell inputs and terminal colours, then derives the other shell
roles. Ballpaper exports all roles, but Noctalia may display a derived role
differently, especially after manual derived-role edits. Export reports this
constraint for edited custom associations. The portable bundle retains every
colour exactly. Do not use Noctalia's derived output as a lossless replacement
for the portable bundle. Generator revisions can also differ between installs.

Only **Apply to Noctalia** uses IPC. It first synchronises Noctalia's
`wallpaper.last.path` palette reference with the theme's linked wallpaper, without
editing favourites or per-display wallpaper assignments. When an unedited import
matches Noctalia's active saved preset, it selects that original source and scheme;
Noctalia resolves the colours using its installed generator or palette asset.
Imports with edits, extra colour transforms, or no matching active preset use a
collision-checked, content-addressed custom palette instead.

Ballpaper reads back the active scheme and explicit light/dark mode before reporting
success. Noctalia versions that give favourites priority over global settings can
still override an edited custom palette; this is reported as an application error
and the favourite is preserved. Selecting a native preset is not a lossless replay
of an old imported copy if Noctalia's generator or palette asset has since changed.
The portable copy remains intact in Ballpaper.

Offline export does not activate themes. The old
opt-in `colors noctalia-saved on` live-favourite target remains available for
compatibility; it is separate from one-time imports and requires running Noctalia.
Hellwal exports retain its 16-slot template syntax and legacy aliases.

## Storage and editing precedence

Named and per-wallpaper TOML records migrate from version 1 to version 2 on load.
Names, wallpaper associations and original colour strings survive. Missing roles
are supplemented; legacy ANSI aliases remain linked to terminal ANSI roles.
The current palette remains in `$XDG_STATE_HOME/ballpaper/palette.json`.

Its nested `theme.version = 2` document contains source identity, generator recipe
and revision, original dark/light colour roles, adjustment layers, manual
overrides, mode policy and namespaced source extensions. Top-level `colors` stores
resolved values for consumers, so saved themes need no upstream assets or backend
process to display. Raw imported palette data is retained in `extensions.noctalia`;
configuration services, IPC settings and credentials are not part of the model.

Resolution order is: **original → source parameters → whole-palette adjustment →
group adjustment → role adjustment → manual override**. Hex spelling and alpha
remain exact when a value is unmodified. Regeneration retains editing layers and
stores the preceding original/recipe in `extensions.previous_generation`.

```sh
ballpaperctl colors generate /path/wallpaper.png m3-tonal-spot
ballpaperctl colors mode dark
ballpaperctl colors set primary '#AbCdEf'
ballpaperctl colors adjust light group:surfaces brightness 105
ballpaperctl colors reset light adjustments
ballpaperctl colors reset dark primary
ballpaperctl colors contrast dark on_surface surface
ballpaperctl colors improve-contrast dark on_surface surface
ballpaperctl palettes save 'My theme'
ballpaperctl palettes bind /path/wallpaper.png
```

## Verification and upstream updates

Meson runs `portable-themes` with helpers deliberately unavailable. Fixtures cover
all ten schemes, 50 full-palette goldens, PNG/JPEG/WebP, transparency and EXIF
orientation, migration, reversible edits, source parameters, all import source
types, collisions, missing assets, round trips and editor-independent following.

`tests/theme_editor_ui.py` uses private XDG directories and a private headless
Sway compositor. It exercises role selection, hex input, picker controls,
contrast, undo/redo, the comparison divider, 1280×900 and 720×540 layouts,
application colours, visual source choices, one-time import and wallpaper following
with Noctalia/Hellwal disabled. It launches the nested build from outside the
checkout without asset-path overrides. The `asset-paths` test covers nested,
out-of-tree and installed asset resolution.
`tests/theme_upstream_parity.py` additionally checks the installed Noctalia's
independent decoder and fixed-palette/terminal parser; that executable is used
only for verification.

`tests/theme_reference.cpp` builds the pinned upstream generation and resizing
sources unchanged, with a small decoder bridge to the extracted Wuffs/WebP code.
The separate installed-Noctalia checks cover that decoder bridge. Reference-build
instructions are in `tests/theme_reference.sh`. Upstream revisions and adaptation
notes are recorded in `vendor/noctalia-theme/UPSTREAM.json`. Noctalia's optional
HEIF/JPEG-XL/icon codecs are not bundled; native generation reports an error for
unsupported formats. Video wallpaper generation uses Ballpaper's FFmpeg poster
path and does not promise parity with a separately chosen Noctalia video frame.

## Running a development build

`./build/parity/ballpaper --windowed` resolves fonts, logos and Studio lighting
assets from the source checkout, including nested build directories. Launching
from a different working directory does not require environment overrides or
asset symlinks. Out-of-tree Meson builds use their configured source directory;
installed builds prefer the assets packaged beside the executable.
