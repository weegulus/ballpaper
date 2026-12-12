# Configuration

Ballpaper stores preferences in TOML per user and honours the XDG base directories.
Prefer the app's settings pages to editing files while it is running.

## Files and directories

| Default location | Purpose |
| --- | --- |
| `~/.config/ballpaper/buckets.toml` | Overlapping buckets, active bucket, rotation intervals/order and workspace assignments |
| `~/.config/ballpaper/picker.toml` | Last main-picker view |
| `~/.config/ballpaper/wallhaven.toml` | Wallhaven username, filters and saved searches; API keys are kept in the desktop keyring |
| `~/.config/ballpaper/layer.toml` | Selector layouts and saved library |
| `~/.config/ballpaper/effects.toml` | Imported effect definitions and hidden effects |
| `~/.config/ballpaper/image-adjustments/*.toml` | Saved adjustments for each image |
| `~/.config/ballpaper/appearance.toml` | App glass, blur, opacity and colour source |
| `~/.config/ballpaper/noctalia-ui.template.json` | Input template registered with native Noctalia |
| `~/.config/ballpaper/noctalia-ui.json` | Incoming resolved Noctalia application colours |
| `~/.config/ballpaper/transitions.toml` | Scheduled image transitions and layer-picker fade timing |
| `~/.config/ballpaper/library-transitions.toml` | Library/Wallhaven effect, duration, direction and window-reveal timing |
| `~/.config/ballpaper/theme.toml` | Enabled theme targets, automatic updates and Hellwal style |
| `~/.config/noctalia/palettes/ballpaper.json` | Generated Noctalia dark/light and terminal palette |
| `~/.local/state/ballpaper/state.json` | Wallpaper assignments, workspace history and rotation pause state |
| `~/.local/state/ballpaper/palette.json` | Light and dark colour palettes |
| `~/.cache/ballpaper/` | Thumbnails and downloaded preview data |

Override the roots with `XDG_CONFIG_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME`.
The control socket is private to your user and keyed by `WAYLAND_DISPLAY` under
`XDG_RUNTIME_DIR`; `BALLPAPER_SOCKET` overrides it for isolated testing.

## Migration from JSON settings

Each preference file migrates automatically when first used. Ballpaper writes the
TOML file atomically with owner-only permissions and retains the original as
`<name>.json.migrated`. Existing TOML takes precedence, including when it has a
syntax error: Ballpaper reports the error instead of loading stale JSON. Invalid
legacy files remain untouched. Migration also covers nested image adjustments,
workspace assignments, folder and Wallhaven bucket sources, and imported shaders.

Deleting a TOML file resets that preference; migration backups are never loaded.
The JSON files still listed above are runtime state or Noctalia exchange data,
not Ballpaper preferences. API responses, IPC and effect import packages retain
their established formats. API keys stay in the desktop keyring.

## Desktop shortcuts

Bind the installed command `ballpaper --layer` in your compositor. Choose an
unused key combination. See the [hotkey examples](../README.md#launch-from-a-hotkey)
for Umbriel, Niri and Hyprland; syntax depends on your compositor version.
Ballpaper does not edit these files for you.

The `--directory`, `--output` and `--view` options choose values for a particular
invocation. Run `ballpaper --help` for accepted options.

## Picker animation

Each layout in `layer.toml` has independent `departure_effect` and
`expansion_effect` settings. Departure moves the unselected pieces away;
expansion grows the selected shape. Both start together, using
`departure_duration_ms` and `expansion_duration_ms` respectively. The
`fullscreen_hold_ms` clock starts only when both finish. A long departure does
not slow expansion, but delays the hold and window reveal.

Use **Layer picker → choose a layout → Departure / Expansion** to choose from
the shared effect library. **Preview mix** plays the complete sequence without
changing the wallpaper. The selected image remains intact while expanding and
holding. The service installs the same image beneath it before windows return.
Legacy `selection_effect` and `selection_duration_ms` fields are ignored and
omitted on the next save.

Wallpaper transitions play behind application windows for automatic rotation.
Library and Wallhaven selections play their own saved transition above the app,
then reveal your windows. Choose it through **Library / Wallhaven → Effect**;
all built-in and imported wallpaper effects are available. Effect, duration,
direction, reveal start and fade duration save immediately in
`library-transitions.toml`. Missing Library settings use the default Crossfade,
independently of the schedule. Command-line choices install directly;
workspace arrivals retain their separate background fade. Configure scheduled
effects through **Schedule**, with previews in **Effects**. Choose:

- **Fixed effect** for one effect with your chosen duration and direction.
- **Random effect · all enabled** to draw from enabled wallpaper effects in **Effects**.
- **Random effect · my set** to check the effects you want in the rotation.

Random choices use each effect's default duration and direction, exclude Instant,
and may repeat. A custom set must contain at least one effect; explicitly selected
hidden effects remain eligible. Imported effects are supported. If every effect
in a set has been removed, rotation falls back to Crossfade. **Same wallpaper on
all displays** uses one effect choice for all displays in that swap. Library and
workspace-arrival effects remain independent.

The separate **Layer picker fade** control in the Library effect panel controls
how the layer picker brings windows back after its fullscreen hold.
Removed effects migrate to Crossfade; the former Workspace Wipe migrates to Wipe.

## Colours and templates

To use Noctalia's colours inside Ballpaper, start native Noctalia and choose
**Appearance → Colour source → Noctalia → Save**. The app registers its template
through Noctalia's IPC and follows palette and application light/dark changes
while open. **Connect / refresh Noctalia** retries setup. **Built-in** restores
Ballpaper's own colours. Noctalia's selected theme is unchanged by connecting.
Missing or invalid updates retain the last valid palette, with built-in colours
used until the first valid export. Theme-linked borders also use this source;
custom border colours are independent.

For scripted setup, run `ballpaperctl appearance connect-noctalia`, then
`ballpaperctl appearance source noctalia` before opening Ballpaper. The connection
owns only `theme.templates.user.ballpaper_ui` in Noctalia's persisted overrides.
It requires native Noctalia's `config-set` and `templates-apply` commands.

Hellwal templates normally live in `~/.config/hellwal/templates/`. Applying a
palette renders them under `~/.cache/hellwal/`. Applications need to be configured
to read those exported files. The Hellwal target does not run application reload commands.
See the [colour commands and template example](../README.md#command-line).

**Colours → Apply theme** lets you enable Noctalia and/or Hellwal templates.
**Apply now** exports the edited palette. The Noctalia target writes `ballpaper.json`
and runs `noctalia msg color-scheme-set custom ballpaper` to activate and refresh it.
Its path uses `NOCTALIA_CONFIG_HOME/noctalia` before `XDG_CONFIG_HOME/noctalia`.

**Follow wallpaper changes** is off by default. Once enabled, successful
wallpaper applies, including automatic rotation and workspace changes, trigger generation; picker browsing and startup/display
restoration do not. Automatic updates also refresh the shared saved palette;
Apply now reloads it unless you have an explicit preview or unsaved colour edit.
The automatic style is independent of the preview style. See [automatic theme updates](../README.md#noctalia-and-automatic-theme-updates)
for commands, multi-display behavior and error reporting.

**Saved Noctalia palettes** on the same page restores the named palette and optional
theme mode saved on a wallpaper favourite in Noctalia. Without a saved palette the
active colours remain unchanged. It is off by default and takes precedence over
automatic Noctalia palette generation, independently of **Follow wallpaper changes**.
Use `ballpaperctl colors noctalia-saved on|off` to configure it from the CLI.
Native Noctalia's merged config export and colour-scheme IPC are required;
wallpaper-generated Noctalia schemes are left unchanged and reported in theme status.

**Colours → Image** stores per-image hue, saturation, brightness and contrast in
`~/.config/ballpaper/image-adjustments/`. Preview, automatic accent matching, reset
and original comparison are drafts until **Save** or **Save & apply**. The latter
also selects the wallpaper. Still-image files remain unchanged. See
[image adjustments](../README.md#adjusting-an-image-to-your-theme) for details.

## Migrating from Papers

Update commands and keybindings from `papers`, `papersd` and `papersctl` to
`ballpaper`, `ballpaperd` and `ballpaperctl`. The old command aliases are no longer
installed to avoid conflicts with GNOME Papers.
On first use, saved settings and state from the old `papers` directories are
copied to `ballpaper`, preserving the originals and existing Ballpaper settings.
Thumbnail caches regenerate. Update compositor rules to match app ID `ballpaper`.

## Buckets and workspace identity

**Workspaces → Per-workspace wallpapers** is off by default. Enable it explicitly
to use workspace assignments and wallpaper history. Disabling keeps the current
wallpaper across workspaces on each display, preserves saved assignments, and
leaves normal rotation running. The setting is `workspace_wallpapers_enabled` in
`buckets.toml`; missing values also mean off. Script it with
`ballpaperctl workspaces enable` or `ballpaperctl workspaces disable`.

Workspaces from previous sessions remain listed while they have a saved wallpaper
assignment. Click **Remove** on an unavailable workspace card to delete its saved
assignment and remove the card. This keeps your wallpaper files and buckets intact.

Bucket edits save immediately and are picked up by the daemon within a second.
**Schedule → Same wallpaper on all displays** shares one selection and timer from
the active bucket across monitors. It defaults to off; saved configurations without
`same_wallpaper_on_outputs` keep independent rotation. Shared mode suspends
per-workspace assignments without deleting them. Paused and stopped displays are
excluded until resumed. The shared wallpaper and random wait survive service
restarts. Use `ballpaperctl buckets same-wallpaper on` or `off` to script the switch.

**Schedule → Swap transition** controls the effect, duration and direction for
all scheduled changes. Each bucket card offers an **Every / Random** dropdown
and inline hours, minutes and seconds fields. Random mode adds a maximum row;
Enter or the small **Save** button saves the timing without leaving Schedule. Wallpaper order (including
shuffle without repeats) is independent of random timing. Turning a schedule off
preserves its timing settings.

The file stores `interval_seconds` as the fixed wait or minimum, with optional
`interval_max_seconds` as the maximum. Both are whole seconds, up to 31536000;
a random range requires a positive minimum no greater than the maximum.
`rotation_enabled` can disable a schedule without clearing its range. Old files
with only `interval_seconds` retain their fixed interval; zero disables rotation.
The service draws one random wait per cycle and persists it with the workspace's
state, so polling and restarts do not redraw it. The existing CLI `rotation`
command sets a fixed interval.

The folder chosen in Library supplies the **All wallpapers** catch-all.
`ballpaperctl buckets directory PATH` changes that folder for scripted setup.

Other buckets can combine individual files with linked folders. Use **Add folders…**
to select one or more existing folders, including their subfolders. Their current
images and videos are scanned when opening or refreshing the bucket and on each
rotation; overlapping sources appear only once. **Remove** unlinks a folder without
deleting files. Missing folders are skipped until they become available again.
Script this with `ballpaperctl buckets add-folder BUCKET FOLDER...` and
`ballpaperctl buckets remove-folder BUCKET FOLDER...`. Folder paths are stored in
the bucket's optional `folders` array, alongside individually selected `members`.

Each bucket has a **Layer picker style** dropdown. **Use default** follows the
layout chosen on the Layer picker page; other choices override it for that bucket.
The picker uses the current workspace's assigned bucket when available. Switching
layouts inside the picker also remembers the choice for that bucket. Layout size
and appearance settings remain shared. `--view` overrides the initial layout for
one launch. Script with `ballpaperctl buckets picker BUCKET fan` (or `default`).

Named Umbriel assignments use the global workspace name, even when it is numeric.
Unnamed workspaces use their immutable `ws-*` identity scoped to the compositor
session; output and index are never the stored identity. Named assignments survive
a compositor restart; unnamed ones require reassignment in a new session.
See [buckets and rotation](../README.md#buckets-workspaces-and-automatic-rotation)
for UI steps, commands, timer behaviour and overview limitations.

Workspace arrivals use a background crossfade to the workspace's saved
wallpaper. The **Workspace fade** slider on Workspaces saves its duration immediately,
from instant to 5000 ms (default 300 ms). Script with
`ballpaperctl workspaces transition 750`. This controls Ballpaper's wallpaper fade,
not the compositor's workspace animation. Workspace arrivals do not advance the
rotation sequence. Scheduled changes keep the configured wallpaper effect,
rendered behind application windows. Workspace
tracking currently supports Umbriel; rendering uses standard layer-shell surfaces.
