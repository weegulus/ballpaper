# Ballpaper

A standalone native Wayland wallpaper application, based on the product and
interaction design of **[skwd-wall by liixini](https://github.com/liixini/skwd-wall)**.
Ballpaper targets Umbriel, Niri and Hyprland. It runs inside an existing session;
there is no compositor fork, Noctalia service or replacement session to launch.

This is a working development preview.

## Run

Repository: [weegulus/ballpaper](https://github.com/weegulus/ballpaper).
Website and guides: [ballpaper.dev](https://ballpaper.dev).
Start with [installation](docs/install.md) or [your first wallpaper](docs/getting-started.md).

The app was previously called Papers. Update commands and keybindings from
`papers`, `papersctl` and `papersd` to `ballpaper`, `ballpaperctl` and `ballpaperd`.
The old command aliases are no longer installed to avoid conflicts with GNOME
Papers. On first use, Ballpaper copies
saved settings and wallpaper state from the old `papers` XDG directories into
`ballpaper`, preserving the originals and any existing Ballpaper settings.
Thumbnail caches regenerate as needed. Update compositor window/blur rules to
match the new app ID, `ballpaper`.

With Nix, from this directory:

```sh
nix run path:. -- --directory "$HOME/Pictures/Wallpapers"
```

### Main wallpaper picker

`ballpaper` opens a wallpaper library with a persistent sidebar. Use **Library**
for local files, **Wallhaven** for online search, and **Colours** for palettes and
theme targets. **Layer picker**, **Effects**, and **Appearance** keep configuration
in one predictable place. Folder, refresh, search, display and fit controls belong
to the library; Save and Apply actions stay at the bottom of their page.
Choose **Folder…** (or **Ctrl+L**), enter a path and choose **Open** to save your
default library immediately for both the app and `ballpaper --layer`. Paths starting
with `~/` work too. `--directory` is a temporary launch override; opening a folder
in the app or saving Layer picker settings makes that library persistent.

Long forms and the effect catalogue scroll with the wheel, touchpad, scrollbar,
or **Page Up/Down**. Headers and footer actions remain visible at 720×540.
Layer picker opens a library of eight illustrated layouts. Choose one to drag its
position, band height, card size or angle on a miniature screen. Explanations
accompany the remaining controls; **Fine controls** exposes exact numeric values.
Colours has **Palette** and **Theme targets** tabs; Effects has **My effects** and **Edit effect** tabs.
Library and Wallhaven share an **Effect** selector beside the view selector, with their own effect, timing and window-reveal settings. These are independent of Schedule. **My effects** is a searchable library with hover
previews; **Add effects** restores removed cards, and **Import effect…** adds
custom JSON/GLSL transitions. See [custom effects](docs/custom-effects.md).

The library starts with **Wall** unless you have saved another view. It has eight
interchangeable views:

| View | Layout |
| --- | --- |
| Slices | Expanding slice carousel; uses the configured slice angle |
| Depth | Perspective stack with distance and opacity falloff |
| Wall | Scrolling rectangular grid |
| Hex | Scrolling honeycomb with hexagonal hit areas |
| Sandy | Wallpaper cards orbiting a ring of sand particles |
| Hand | Overlapping cards fanned around the selection |
| Collection | Tilted, layered wallpaper spread |
| Fan | Tapered wallpaper cards radiating from a shared focal point |

Choose from the **View** menu, use **1–8**, or press **G/Tab** to cycle. Switching keeps the
selected wallpaper, search and display target. The last view is saved in
`~/.config/ballpaper/picker.toml`. `ballpaper --view depth` chooses a view on launch;
other IDs are `slices`, `wall` (or `grid`), `hex`, `sandy`, `hand`, `collection`, `fan`.

Hover or use arrows/wheel to browse; **Z/X** also move left/right. **Click/Enter** applies. **Space** or Preview
shows the whole selected image without cropping; Escape returns to the layout.
Cards include photo/video badges, selection marks and hover colour samples from
the actual image. Videos use poster previews; applying plays the video on the
desktop, with Pause/Mute/Volume controls in the picker. Broken thumbnails show an
error mark while other cards remain usable. Image decoding and the cache are
bounded to nearby cards, and settled layouts do not animate while idle.

Wall and Hex scroll smoothly by rows with the wheel or touchpad. Scrolling stops
at the start/end of the library rather than wrapping. Nearby rows are prefetched,
and grid thumbnails are sized for their cells. Generated thumbnails are reused
across launches in `~/.cache/ballpaper/thumbnails`, invalidated when the source file
changes, and pruned toward a 192 MiB disk budget. Original wallpapers are untouched.


The app starts in a normal window. **F11** or the expand/restore button toggles
fullscreen; all layouts support the 720×540 minimum size. `--windowed` remains
accepted for existing launch commands. `--layer` opens the fullscreen selector.
Launching Ballpaper again activates the existing app window. Settings, Effects,
directory and view arguments are forwarded to that window; a plain launch keeps
your current page. The layer picker can run alongside it.

### Wallpaper-only layer

All eight layouts are also available as a wallpaper-only layer on the active display.
Selections apply to all connected displays by default. Use `--output NAME` to
open the picker on that display and apply only there:

```sh
nix run path:. -- --layer
# Launch a specific layout for this invocation:
nix run path:. -- --layer --view hand
# Choose a specific display or folder:
nix run path:. -- --layer --output DP-1 --directory "$HOME/Pictures/Wallpapers"
```

Open **Layer picker** in the app (or press **F2**, or run `ballpaper --settings`).
Choose a layout card, arrange it visually, then **Save** Slices, Depth, Wall, Hex,
Sandy, Hand, Collection or Fan for
your usual `ballpaper --layer` hotkey. **1–8** or **G/Tab** switches and remembers the
layout for the displayed bucket without applying a wallpaper. `--view` overrides
the saved choice for that invocation. Hover/arrows/wheel browse; click/Enter
applies and closes; Escape cancels. The layer has no toolbar, badges or labels.
Only one layer picker opens per session. Running `ballpaper --layer` again while
it is open leaves the existing picker in place; close it before changing launch options.

Each layout has its **own controls and saved style in the app**. Choose a card
or press **1–8** to open its editor. **Position** places the band (or the fan's
focus); **Band height** resizes it. Card layouts also offer **Card size** and
**Angle**; Sandy adds **Ring size**, and Fan offers **Aim fan** and **Fan opening**. Drag within
the miniature screen to edit the selected property. The preview uses the display's
aspect ratio and the picker's layout geometry. The diagrams are schematic;
**Save & try layer** shows the actual wallpaper layer.

**Fine controls** exposes percentages and precise numeric values for detailed
adjustments. Every setting includes a description. Use the mouse wheel,
touchpad, scrollbar or Page Up/Down to reach additional controls. Save and
Save & try layer remain visible while scrolling. Escape returns to the layout
library before returning to wallpapers.

Depth, Sandy, Hand and Collection also offer **Selected card (orange)** controls.
The **Card preview** dropdown offers **Match cards**, **Free size**, and
**Fixed aspect ratio**. Free size exposes width and height sliders. Fixed aspect
ratio offers a ratio dropdown and one size slider that scales both dimensions
together. Ratios include Match display, 16:9, 16:10, 21:9, 4:3, 3:2, 1:1 and 9:16.
Unselected cards also use one size slider with locked proportions by default;
choose **Independent width & height** to expose separate dimensions.
Hand's width runs along its chosen edge. Save the layout to keep these settings.
Existing profiles retain their saved dimensions. Discrete settings use dropdowns;
numeric settings use sliders. Dropdowns support arrows, Enter and Escape.

**Border colour → Choose colour…** opens a visual shade/saturation square and
hue strip. Hex input is optional. Check **Use theme colour** and choose Primary,
Secondary, Tertiary, Outline, Text or Surface to follow the saved Ballpaper theme.
These are the same semantic colours exported to Noctalia. Linked borders update
when the saved palette changes, including in an open layer picker. Without a
saved palette, the app uses its default theme colours. Unchecking restores your
custom colour; old profiles keep their existing custom borders. Choose **Use
colour**, then **Save** the layout.

| Layout | Controls in addition to its own band and borders |
| --- | --- |
| Slices | Gap, slice angle, corner radius |
| Depth | Card width/height, spacing, perspective angle, depth falloff, corners |
| Wall | Rows, columns, cell gap, corners |
| Hex | Rows, columns, cell gap; hexagonal outlines |
| Sandy | Card width/height, ring width/height, card tilt, corners |
| Hand | Card width/height, spacing, curve angle, top/bottom/left/right edge, corners |
| Collection | Card width/height, spacing, tilt, corners |
| Fan | Spread, aim angle, wallpaper count, gap, screen edge, four focus distances, centre opening |

Choose the effect, duration and direction under **Schedule → Swap transition**
to configure scheduled wallpaper rotation. **Library / Wallhaven → Effect**
chooses a separate transition for selections made in the app, including built-in
and imported wallpaper effects. Its effect, duration, direction and window-reveal
timing save immediately and persist across layouts and restarts. Workspace arrivals
retain their separate background fade.

Layer pickers use two independent choices from the Effects library:
**Departure** moves the other pieces away and **Expansion** grows the selected
piece. Spinning slats retains the original Studio geometry and lighting with
the selected wallpaper on both faces.

Departure and expansion start together, each taking 500–10000 ms. Expansion
keeps its own pace when departure is longer. The fullscreen hold (0–3000 ms)
starts only after both finish. The selected image stays intact while the service
installs the same wallpaper underneath, then the picker fades to reveal windows.
The wallpaper never disappears and returns during handoff. Older picker transition
choices are ignored and removed when the profile is next saved.

**Browse** opens the unified library filtered to the role. **Preview mix** plays
the complete combination over a mock desktop without applying a wallpaper or
saving settings. **Save** keeps the current picker's choices; **Save & try layer**
opens the real layer. **Reset** affects only that picker. Escape during movement
restores the picker without changing the wallpaper; installation errors also
restore the picker. These animations apply to still wallpapers; video playback
is unchanged.

Effects process Ballpaper's pixels only. Transparent holes reveal the actual
live windows and desktop beneath; they do not distort those applications.
No compositor shader extensions, screen capture or Umbriel-specific API is used.


**Reset** restores only the layout being edited. Wall and Hex default to a
full-screen multi-row grid, independently of the Slices band. Depth and Sandy
start with larger cards. Sandy keeps a complete ring throughout rotation.
Existing Slices settings are preserved when upgrading; other layouts start with
their own defaults.

**Fan** is layout **8** (`ballpaper --layer --view fan`). Every wallpaper is a
radial sector of the same circle. Widths, taper and reach are automatic, so there
are no independent angles or widths to match. The default 360° spread fills the
canvas from any focal point; the viewport clips the part outside the screen.
**Wallpaper count** divides that spread into equal sectors. **Gap = 0** joins
neighbouring sectors, including while browsing; positive values add an explicit
pixel gap. **Centre opening = 0** lets all sectors meet at the focal point.
At 360°, the ring uses complete slices with no fixed clipping seam. New library
items blend into a whole rear slice during movement; settled slices show one image.
For Fan, hovering highlights/selects the visible slice without rotating the ring.
Click or Enter applies it. Arrows and the mouse wheel rotate the ring one step at
a time from its current position, independently of which slice was hovered.

**Distance from top/bottom/left/right** positions that point. Opposite controls
describe the same coordinate, so they change together. Negative distances move
it outside the canvas. **Screen edge** rotates the fan and its focus, while
**Spread** can limit it to a semicircle or a smaller arc if desired.
To aim from a corner, use **Place focus** to set the origin, then **Aim fan**
and click or drag toward the opposite corner or any other point in the miniature.
The arrow shows the centre direction. **Fan opening** changes the spread
independently; reduce it below 360° to see the fan's outer edges. **Fine controls →
Aim angle** provides exact clockwise degrees from up. The aim is saved for both
the main app and the layer picker; old profiles retain their screen-edge direction.
Old taper, length, corner and angle settings are ignored automatically; saved
focus, edge, borders and transition preferences are retained. Fan still has its
own departure animation, and Hand is unchanged.

Zero corner radius gives straight corners; zero border width disables borders.
Card sizes and bands use percentages; gaps, radii and borders use logical pixels.
Hand's width follows the selected edge and its height extends inward from that
edge. Curved and overlapping desktop layouts can extend beyond their placement
band, matching the editor diagram; those visible card portions remain clickable.
Grids stay clipped to their viewport. Transparent gaps show the desktop.

**Save** persists the style and current library. **Save & try layer** saves and
opens the selector; Escape closes it and returns to settings. The selector has no
controls or decoration. Hover, arrows and wheel browse. In Slices, wallpapers glide through
a continuous carousel and expand into the centre; shared moving edges preserve
the configured spacing during rapid input, reversals and wrapping. Neighbouring
images are prefetched ahead of travel at a resolution matched to the band; if
decoding falls behind, movement eases towards a loaded slice. Holding an arrow
browses continuously without queuing moves; releasing it settles on the nearest
wallpaper. Individual arrow taps still advance one wallpaper each. Hover selects
once per slot entry, avoiding repeated advances as images move under the pointer.
**Z/X** work like Left/Right, including holding and releasing. Wheel bursts keep
only a short target ahead of the visible position and settle promptly when input stops;
reversing the wheel discards pending movement in the old direction.
**Enter or left click** applies the selection to all displays and closes
(or only the display named with `--output`);
**Escape** cancels. Clicking a gap does not apply anything. Videos use still
thumbnails while browsing. An empty/unreadable library reports an error in the
terminal. The regular window remains available for search, Wallhaven and colours.

Settings are stored in `$XDG_CONFIG_HOME/ballpaper/layer.toml` (normally
`~/.config/ballpaper/layer.toml`). They are read on each launch; existing open layers
keep their current settings. `--directory` overrides the saved library for that
invocation. Defaults preserve the original full-height, gapless, straight slices.

### Buckets, workspaces and automatic rotation

Workspace-specific wallpapers are opt-in. **Workspaces → Per-workspace wallpapers**
defaults to **Off**. While off, workspace changes keep the current wallpaper on
each display and the normal schedule continues. Turning it back on restores saved
assignments. The equivalent commands are `ballpaperctl workspaces enable` and
`ballpaperctl workspaces disable`.

Use **Buckets** to organise wallpapers into overlapping groups. Create a bucket,
then use **Add folders…** to link existing folders, **Add files…** to choose
individual files, or **Select from Library** to choose existing wallpapers.
Linked folders include their subfolders. New or removed wallpapers are picked up
when the bucket is opened, refreshed or used for rotation. Overlapping folders
and individually added files appear only once. Removing a folder from a bucket
leaves its files untouched.

Library's **Select** mode
shows checkboxes on each card, plus **Select all**, **Clear**, and **Add to bucket…**.
Accepting the chooser adds the selected files or folders immediately, even without a configured
Library folder. From Library, choosing a destination adds the selection in one
step; starting from a bucket keeps that destination for the return action.
The member list's **Remove** action removes membership only; files stay on disk.
A wallpaper can belong to any number of buckets. **All wallpapers** always contains
the supported images and videos in your library folder.

Choose **Use in Library and layer picker** to save the active bucket.
The library and every layer-picker layout use that bucket. A workspace assignment
can override the layer picker's bucket on its target display. Empty buckets do not
fall back to unrelated images: the layer reports that no wallpapers are available,
and automatic rotation keeps the previous wallpaper with an error in `status`.

Each bucket also has a **Layer picker style** dropdown. Choose a layout or **Use
default** to follow the Layer picker page. Layout shortcuts inside the picker save
to the bucket being displayed, including workspace-assigned buckets. Layout sizes
and appearance remain shared.

The separate **Schedule** page configures each bucket, including All wallpapers.
Turn on **Same wallpaper on all displays** to use one wallpaper choice and one
timer across monitors, including shuffle and random intervals. It uses the active
bucket and temporarily suspends per-workspace assignments, preserving them for
when the switch is off. The switch is off by default, so existing schedules keep
their independent per-display choices. Paused or stopped displays stay unchanged;
resuming them rejoins the shared selection. **Next now** advances the shared
selection for all unpaused displays. A manual apply to all displays restarts the
shared wait; an explicit single-display apply lasts until the next shared change.

Each bucket card has an **Every / Random** dropdown and compact hours, minutes
and seconds fields. Edit them in place and press Enter or the inline **Save**. Mixed durations such as 1 hour 30 minutes are supported. Random timing
draws a new wait between the minimum and maximum after each wallpaper change.
The chosen wait survives polling and service restarts. **Off** preserves the
saved interval; setting a fixed interval to zero also disables rotation.
The **Swap transition** controls at the top set the effect, duration and direction
for all schedules. **Preview…** opens the effect library.
Choose shuffle without repeats, name A–Z,
name Z–A, newest first or oldest first. Date ordering uses file modification time.
**Pause all**, **Resume all** and **Next now** control the service on all displays;
the CLI also accepts a single output for pause and resume. With independent
scheduling, Next can target one output; shared scheduling advances the group.
Next also resumes rotation on the requested output(s).
Bucket edits save immediately. Enabling a timer or assigning a workspace starts
`ballpaperd` if necessary, so rotation continues after the app closes.

The separate **Workspaces** page lists Umbriel workspaces live, including unnamed
workspaces. Each card shows its display, window count and current-workspace status.
Use its dropdown to choose a bucket or return to the default; **Image…** opens the
native chooser for a fixed wallpaper. An older wallpaper service gets a separate
notice with **Restart service**, while your workspaces remain visible.
Fixed wallpaper assignments do not rotate. Unassigned workspaces use the active
bucket's timer, while keeping their own last wallpaper and rotation sequence.

Umbriel's global names, including numeric names such as `"1"`, identify named
workspaces independently of their output. Unnamed workspaces use Umbriel's stable
`ws-*` ID for the compositor session; their current index/output are used only to
locate them, never as their saved identity. Assignments follow moves between outputs,
including when a global output gives an unnamed workspace a name. Named assignments
persist across compositor restarts; unnamed assignments remain valid across daemon
restarts but do not attach to reused IDs in a new compositor session. Use named
workspaces for permanent assignments.

Unavailable workspaces with saved assignments remain visible. Click **Remove** on
one of these cards to delete its saved assignment and remove it from the list.
Wallpaper files, buckets and current-session workspace assignments stay intact.

The daemon subscribes to Umbriel workspace events and changes each output's wallpaper
when its active workspace changes. Layer-shell wallpapers are output surfaces, so
this does not provide different images simultaneously in workspace-overview cards.
On workspace arrival, the workspace's saved wallpaper fades into the background
with a quiet crossfade, without selecting a new wallpaper or covering windows.
The **Workspace fade** slider controls its duration from instant to five seconds
(default 300 ms), independently of the compositor animation and scheduled effects.
The CLI equivalent is `ballpaperctl workspaces transition 750` in milliseconds.
Timers advance visible workspaces only; returning starts
a fresh interval. Timed rotation uses the selected effect on the background layer,
so it never covers application windows. Current selections and timer timestamps
survive daemon restarts; the in-memory shuffle deck starts a new cycle on restart.
`ballpaperctl stop` also suspends automation for its output until an explicit apply,
resume or next request.

```sh
ballpaperctl buckets directory ~/Pictures/Wallpapers
ballpaperctl buckets create Nature
ballpaperctl buckets add Nature ~/Pictures/Wallpapers/forest.jpg ~/Pictures/Wallpapers/lake.png
ballpaperctl buckets add-folder Nature ~/Pictures/Nature ~/Pictures/Landscapes
ballpaperctl buckets remove-folder Nature ~/Pictures/Landscapes
ballpaperctl buckets activate Nature
ballpaperctl buckets same-wallpaper on
ballpaperctl buckets rotation Nature 600 shuffle
ballpaperctl buckets rotation all 3600 newest
ballpaperctl workspaces
ballpaperctl workspaces assign-bucket 1 Nature        # global name "1"
ballpaperctl workspaces assign-image chat ~/Pictures/Wallpapers/lake.png
ballpaperctl workspaces assign-bucket 2 Nature --output DP-1  # resolve current position to stable identity
ballpaperctl rotation pause DP-1
ballpaperctl rotation resume DP-1
ballpaperctl rotation next DP-1
```

CLI bucket edits work without the daemon; run `ballpaperd` to apply assignments and
timers. Position-based CLI selection requires its live Umbriel workspace inventory.
All Ballpaper preferences use TOML. Legacy JSON settings migrate on first use,
with `.json.migrated` backups retained and existing TOML taking precedence.
The app and CLI share `buckets.toml`; edits are atomic and locked against concurrent
writers. Missing files are skipped without erasing their saved memberships.

### Glass and app transparency

Open **Appearance**, press **F3**, or run `ballpaper --appearance`.
From the fullscreen slice selector, F3 closes the layer and opens Appearance;
F2 opens Selector settings. Neither shortcut applies the selected wallpaper. Glass buttons are translucent,
with rounded rims and crisp text. Switch **Button finish** to **Flat** if preferred.

**Background opacity** controls the panel tint over the desktop. Ballpaper does
not draw an image behind its controls. Old app backdrop settings are ignored;
saving appearance removes them while preserving opacity and other settings.

**Colour source → Noctalia** makes Ballpaper follow Noctalia's application palette
and resolved light/dark mode. Start native Noctalia, select **Noctalia**, then
**Save**. Selection connects automatically; **Connect / refresh Noctalia** retries
setup if the shell was unavailable. **Built-in** restores Ballpaper's own colours.
The source changes surfaces, text, accents, glass/flat controls and theme-linked
picker borders. Custom border colours remain independent.

Ballpaper registers `theme.templates.user.ballpaper_ui` through Noctalia's
`config-set` IPC and requests `templates-apply`. Noctalia renders the active app
colours to `$XDG_CONFIG_HOME/ballpaper/noctalia-ui.json`; Ballpaper checks it every
second and keeps the last valid palette if an update is missing or malformed.
Before the first valid export it uses built-in colours. A separate shell-mode
override in Noctalia does not change the mode used by applications.
This requires native Noctalia with `config-set` and `templates-apply` support.
The connection does not select a Noctalia theme or export Ballpaper colours to it.
Existing **Colours → Theme targets** export settings remain explicit and separate.

For setup from the command line:

```sh
ballpaperctl appearance connect-noctalia
ballpaperctl appearance source noctalia
# Restore the built-in colours:
ballpaperctl appearance source builtin
```

CLI source changes take effect when the app next opens. Selecting Built-in stops
following the export; the registered template remains available for reconnecting.

Frosting requests real desktop blur across the app background, including cards
and menus, using `ext-background-effect-v1`. This optional protocol is supported by Umbriel,
[Niri 26.04+](https://github.com/niri-wm/niri/wiki/Window-Effects), and
[current Hyprland](https://github.com/hyprwm/Hyprland/blob/main/src/protocols/BackgroundEffect.cpp).
Ballpaper detects support instead of checking a compositor name. Older or unsupported
compositors use a darker tint inside glass controls as Frosting increases, keeping
labels readable without pretending to blur the desktop. Frosting 0 retains clear
translucency. Their own window rules may still supply blur.
Appearance reports whether client blur is advertised, which is not a guarantee
that compositor policy permits it for Ballpaper.

**Frosting** is configurable from 0–100% with a slider, minus/plus, or Up/Down.
Zero clears Ballpaper's blur request; nonzero requests blur and
adjusts the glass veil. The compositor controls the actual blur radius and passes:
the protocol does not provide a client strength setting. Button finish is independent
of background blur. Umbriel must allow `appearance.blur.client_requests`
and have blur enabled. Requests follow the window size.

#### Optional Umbriel desktop distortion

[Umbriel PR #931](https://github.com/noctalia-dev/umbriel/pull/931) adds backdrop
shaders that run before client content, preserving text. An optional preset is
installed at `share/ballpaper/umbriel/ballpaper-glass.toml`, next to its GLSL shader.
Add that TOML path to your existing Umbriel `[include].files` to enable it for
app ID `ballpaper`. It adds gentle scene distortion and a custom blur kernel.
The constants in `ballpaper-glass.glsl` control its strength; the app slider does
not control this compositor preset. No compositor configuration is changed automatically.

This is a window-level Umbriel enhancement, not a portable per-button lens API.
Umbriel clips the preset to non-empty client blur regions when it honors those
requests. With an empty request (zero frosting), PR #931 can
apply the preset across the translucent window instead. Remove the preset rule
or set `backdrop_effect = "off"` to disable that compositor-owned effect. Normal
client-requested blur needs no custom preset and is the portable default.

Drag **Background opacity**, use minus/plus, or press Left/Right for five-point
steps. Home/End select 0%/100%; G changes finish and C changes
colour source while Appearance is open.
Changes preview live; **Save** (Ctrl+S) keeps them and **Revert** restores the
last save. Backgrounds start at 75% opacity. Cards, menus and search fields use
the same opacity without accumulating extra tint where surfaces overlap. Text, colour swatches and gallery
images stay opaque; glass buttons transmit the backdrop. Settings live in
`$XDG_CONFIG_HOME/ballpaper/appearance.toml`. These controls affect the main app,
not wallpaper rendering or the wallpaper-only selector layer.

### Launch from a hotkey

Bind `ballpaper --layer` in your compositor. The main window need not be running.
Use the installed executable or an absolute path such as
`/home/barrulus/dev/ballpaper/result/bin/ballpaper`. Choose an unused shortcut; these
examples use **Super+Shift+W** and do not modify your compositor configuration.

Umbriel, in its existing `[keybinds]` table:

```toml
"Mod+Shift+W" = { action = "spawn ballpaper --layer", repeat = false }
```

Niri, inside its existing `binds` block ([upstream binding examples](https://github.com/YaLTeR/niri/blob/main/resources/default-config.kdl)):

```kdl
Mod+Shift+W repeat=false { spawn "ballpaper" "--layer"; }
```

Hyprland, matching the Lua configuration used by the test VM:

```lua
hl.bind("SUPER + SHIFT + W", hl.dsp.exec_cmd("ballpaper --layer"))
```

Older Hyprland configurations using `.conf` syntax use:

```ini
bind = SUPER SHIFT, W, exec, ballpaper --layer
```

Or build an installable package, then run its picker:

```sh
nix build path:.
./result/bin/ballpaper
```

The picker starts `ballpaperd` when you first apply a wallpaper. Closing the picker
leaves the service and wallpaper running. No login configuration is changed.
Stop Ballpaper's wallpapers with `./result/bin/ballpaperctl stop`; this clears saved
assignments but keeps the service available. Terminating `ballpaperd` preserves its
assignments, which it restores on its next start.

An existing wallpaper provider can cover Ballpaper's background surfaces. Disable
that provider in its own configuration for testing; Ballpaper does not terminate
another application's services. See [the VM checklist](docs/VM_TESTING.md) for
the existing desktop test VM.

### Wallpaper transition effects

Open **Effects**, press **F4** in the app or selector, or run
`ballpaper --effects`. Choose a card from **My effects** to open its editor.
Its preview cycles through images in your current local library (and current
local search), starting with the selected image. Empty libraries use two bundled
samples, which also appear on the effect cards. From Wallhaven, Effects opens the local library;
it never downloads remote originals just to preview an effect.

Choose **Instant, Crossfade, Slide, Wipe or Dissolve**. Slide and Wipe use the
direction control. Set transition duration from 100–5000 ms and the settled
hold between preview changes from 0.5–30 seconds. Effect changes update the
running preview immediately. **Previous/Next** or Left/Right browse the library,
wrapping at its ends; **Play/Pause** or Space controls automatic cycling. Pause
also freezes an active transition; manual browsing still plays one transition.
Unreadable images are skipped. A single image remains still.

The effect library also includes three **skwd Studio** transitions from the
[reference animation](https://github.com/user-attachments/assets/5c082aa5-d946-4b7d-b613-488ee1afcb64):
**Sunlit arcade** (camera movement through lit columns), **Spinning slats**
(a rotating three-dimensional assembly), and **Photo cutout** (a scalloped mask,
monochrome stage and colour reveal). Click the effect name to return to the library, or use
the adjacent arrows / E to cycle effects. Choosing a Studio effect loads its
original timing: 3.1 seconds for Arcade, 3.4 seconds for Slats/Cutout; duration
remains editable. These effects follow their own choreography rather than the
Slide/Wipe direction control. They use adapted MIT-licensed skwd shaders and
lighting resources, with attribution in `THIRD_PARTY.md`; no Rust is required.

The Effects library includes automatic wallpaper swaps, departures and expansions. Role tags and the role filter show where each effect can
be used. Search includes names, descriptions and roles. **Hide** removes a card
from the visible library without breaking saved assignments; **Add effects**
restores hidden entries. Imported shaders currently support wallpaper changes.

The community selection includes Iris, Burn, Shatter, Tile Gravity, Glitch,
Dust Cloud, Transporter, VHS Ripple, CRT Scanline, Melt, Sand Collapse,
Venetian Blinds, The Anomaly, Fractal Iris, Ghostly Tear, Rangoli Iris and
Witching Hour. VHS distorts an in-place blend; it no longer slides the scene.
Directional controls follow each effect's actual motion. Vine Plait, Blood
Sweep, Vampire Blood Wash and Noctalia Wave have been retired. Existing
references migrate to Crossfade; the duplicate Workspace wipe migrates to Wipe.
Their saved timing is retained. All effects render within Ballpaper.

**Save** (Ctrl+S) stores the desktop default in
`$XDG_CONFIG_HOME/ballpaper/transitions.toml`. Schedule also offers a random effect
from all enabled wallpaper effects or a custom set. Random choices use each effect’s
default timing and direction; shared displays receive the same effect. **Revert** restores the last save;
**Reset** previews the original 300 ms crossfade. Previewing and saving never
apply a wallpaper or start desktop rotation. The preview hold time is only for
the app. Automatic rotation reads the saved effect, direction and duration
without a daemon restart and animates behind open windows. Library and Wallhaven
selections use their own **Effect** settings from
`$XDG_CONFIG_HOME/ballpaper/library-transitions.toml`, play above the app, then
reveal your windows. Neither action changes the other's saved settings.
`ballpaperctl apply` installs directly without playing a swap effect.

In **Library / Wallhaven → Effect**, **Window reveal starts** chooses when the
app returns during the transition (0–100%, default 70%). **Window fade duration**
controls that reveal (100–5000 ms, default 900 ms). **Reset window timing** restores
these two defaults without changing the selected effect. The separate **Layer
picker fade** applies after departure, expansion, fullscreen hold and wallpaper
installation in `--layer`. Effects previews stay inside the app.

The app preview and desktop use the same native GPU renderer. This first set
supports image-to-image transitions; videos are excluded from the effect
preview, and image/video handoffs retain their existing cut behaviour.

## Available in this preview

- Eight native shader picker views, folder selection by path, recursive local
  browsing, asynchronous thumbnails, name search, hover and keyboard navigation.
- PNG, JPEG and WebP images, per-display assignments, cover/contain/stretch/centre
  fitting, a unified, role-tagged effect library, reconnect handling and restart restoration.
- Local MP4, MKV, WebM, MOV and M4V video through supervised **mpvpaper/libmpv**;
  looping, thumbnails, per-display pause/resume, mute and volume. Videos start
  muted. Image/video handoffs do not yet crossfade.
- Wallhaven discovery, filters, saved searches, public/private collections and
  keyring-backed accounts. Collections and searches can supply linked buckets,
  refreshed hourly with offline retention. SFW is the default. Results use the
  existing gallery, effects and bucket controls; Details offers tags, related
  wallpapers and uploader browsing. Full-resolution downloads go to the chosen
  library's `Wallhaven/` directory. Each download has a
  `.source.json` companion containing its source links. Wallpaper artwork retains
  its original rights; it is not covered by Ballpaper's MIT licence.
- Hellwal generation with comfort, classic, neon and monochrome styles, 16
  editable colour slots, separate light/dark edits, a live sample and saved
  palettes. **Apply theme** opens target settings for Noctalia and Hellwal templates,
  with optional automatic updates after a wallpaper is applied.
  Preview generation does not render templates or change terminal colours.
- JSON command-line control, bounded image decoding, failed-load recovery,
  atomic private state files and cancellation of helper work on shutdown.

Keyboard: **Ctrl+L** edits the folder, **Ctrl+F** searches, **arrows** select,
**Enter** applies, **1–8/G** switches gallery layout, **Space** previews,
**F11** toggles fullscreen, **C** opens Colours, **W** opens
Wallhaven and **Ctrl+A/Ctrl+V** replaces or pastes text in editable fields. **Escape** dismisses the current editor/view or closes the picker.
Wallhaven searches run on Enter. In Colours, **Page Up/Down** scrolls the palette,
**Enter** edits the first visible role, **L** toggles light/dark, **G**
generates a new palette and **Ctrl+S** saves. Click any swatch to edit that role.

## Command line

Start `ballpaperd` in a terminal when diagnosing service errors. `ballpaperctl apply`
queues a load; `ballpaperctl status` reports completion or a per-output error.

```sh
ballpaperd
ballpaperctl outputs
ballpaperctl apply /absolute/path/image.jpg --output DP-1 --mode cover
ballpaperctl apply /absolute/path/movie.mp4 --output DP-1
ballpaperctl pause DP-1
ballpaperctl resume DP-1
ballpaperctl unmute DP-1
ballpaperctl volume 30 DP-1
ballpaperctl status
ballpaperctl stop DP-1

ballpaperctl colors generate /absolute/path/image.jpg neon
ballpaperctl colors set color4 '#b5c7ff'
ballpaperctl colors mode light
ballpaperctl colors show
ballpaperctl colors apply
```

Omitting an output targets all current displays. Colour commands do not require
the wallpaper service. They read/write the same palette as the picker.

Hellwal templates belong in `$XDG_CONFIG_HOME/hellwal/templates/` (normally
`~/.config/hellwal/templates/`). For example, a file containing
`accent=#%%color4.hex%%` exports the edited colour to the same filename under
`$XDG_CACHE_HOME/hellwal/`. `%%wallpaper%%` retains the original wallpaper path.
Background aliases `color0`; foreground, cursor and border alias `color15`.
The editor/export currently covers the 16 slots and these aliases, not Hellwal's
additional comfort-mode special variables. Applications must be configured to
consume the exported files; Ballpaper does not run reload scripts or change terminal
colours. Existing Matugen palettes remain readable but must be regenerated with
Hellwal before export; Matugen template syntax is not compatible.

### Noctalia and automatic theme updates

To restore a palette saved on a Noctalia wallpaper favourite, enable **Colours →
Theme targets → Saved Noctalia palettes**. Selecting that wallpaper in Ballpaper
then selects its saved built-in, community (for example Jiva), or custom palette,
including its saved dark/light/auto mode if present. A wallpaper without a saved
palette keeps the current theme. This option works independently of generated
theme targets and takes precedence over automatic Noctalia exports; Hellwal can
still follow wallpaper changes separately. Explicit **Apply now** still exports
the Ballpaper palette.

```sh
ballpaperctl colors noctalia-saved on
# Disable saved-palette following:
ballpaperctl colors noctalia-saved off
```

This requires native Noctalia with `config export merged --credentials omit` and
colour-scheme IPC support. Noctalia merges its configuration fragments and saved
state; Ballpaper never edits the favourites. Paths match by full path or the same
file, including symlinks. Portable paths use Ballpaper's environment to expand
`~`, `$NAME` and `${NAME}`. Wallpaper-generated Noctalia schemes are left untouched
and reported in `ballpaperctl status`, since they depend on Noctalia owning the
palette's wallpaper input. Browsing and restarting Ballpaper do not select a theme.

In **Colours → Apply theme**, enable **Noctalia**, then use **Apply now** to export
the current palette, including edits. Ballpaper writes both dark and light variants
and terminal colours to `~/.config/noctalia/palettes/ballpaper.json`, then selects
`custom ballpaper` through Noctalia IPC. This also refreshes an already-selected
palette. Noctalia must be installed and running; its own dark/light/auto setting
remains in control. The destination honours `NOCTALIA_CONFIG_HOME`, then
`XDG_CONFIG_HOME`; both are base directories, with `noctalia/palettes/ballpaper.json`
appended.

Shell surfaces use a restrained tint from the primary wallpaper accent, with
separate background, raised-panel and hover tones bounded for dark/light mode.
Shell accents retain their hue and saturation; only their lightness is adjusted
when needed to reach 4.5:1 text contrast across those surfaces. Body text receives
the same contrast check. Readable accents stay unchanged. This adaptation applies
only to Noctalia's shell roles: terminal ANSI colours and Hellwal template exports
retain the original palette values, including manual edits.

Enable **Follow wallpaper changes** to regenerate colours after each successfully
applied wallpaper. Scrolling, highlighting, generating a preview, cancelling the
picker, failed wallpaper loads, and restoring displays do not change the theme.
Generation runs in the background and newer successful selections supersede older
work. A single apply to several displays generates one palette; separate applies
use the most recently requested wallpaper that succeeds. Videos use a still frame.

Targets and follow preferences persist in `~/.config/ballpaper/theme.toml` and are
off by default. The automatic style is saved separately from the palette editor.
Automatic updates publish the new colours to the shared saved palette, so **Apply
now** uses the latest wallpaper's colours even if the editor was already open.
An explicit Generate preview or unsaved colour edit remains a draft until you save
or apply it; the next automatic wallpaper update replaces the saved palette.
Turning follow off keeps the last exported theme. You can enable multiple targets;
Hellwal still needs user templates and does not reload consuming applications.

```sh
ballpaperctl colors targets noctalia
ballpaperctl colors apply
ballpaperctl colors follow on
ballpaperctl colors style comfort
# Disable automatic changes later:
ballpaperctl colors follow off
```

`colors apply noctalia` performs a one-time export without changing target/follow
settings. `colors targets` shows preferences; `colors targets none` disables all
automatic generated targets; saved Noctalia following has its own switch. For compatibility, bare `colors apply` uses Hellwal templates
when no targets are configured. `ballpaperctl status` includes a separate `theme`
status with background-job activity and errors; theme failures do not undo a
successful wallpaper change.

### Adjusting an image to your theme

Select a still image and open **Colours → Image**, or press **I** in the library.
The dedicated image page previews hue, saturation, brightness and contrast edits.
**Show original** compares against the source; **Reset adjustments** previews a
neutral edit and **Revert** returns to the saved settings.

**Match a theme accent** shifts the image's dominant hue towards the selected
primary, secondary or tertiary colour and estimates saturation and brightness.
It is a starting point you can refine with the sliders. The source theme is shown
under the buttons: use **Appearance → Colour source → Noctalia** to match the
connected Noctalia palette, or save a Ballpaper palette in **Colours**. Nearly
neutral images need manual adjustment because there is no dominant hue to shift.

**Save** stores settings for the image; **Save & apply** also selects it as the
wallpaper. The original file is never rewritten. Settings live in
`~/.config/ballpaper/image-adjustments/` and apply to local library previews and
future wallpaper selections, including rotation and restart restoration. Leaving
the editor discards unsaved edits. Video adjustment and exporting edited image
files are not supported. Palette generation still samples the original image.

State lives in `$XDG_STATE_HOME/ballpaper/` (normally `~/.local/state/ballpaper/`).
`state.json` stores wallpaper assignments; `palette.json` stores both colour modes.
Cache files live in `$XDG_CACHE_HOME/ballpaper/` (normally `~/.cache/ballpaper/`).
The control socket is private to the user and keyed by `WAYLAND_DISPLAY` under
`XDG_RUNTIME_DIR`. `BALLPAPER_SOCKET` can override it for isolated tests.

## Build without Nix

Ballpaper uses C++23, Meson, Ninja, Wayland/EGL/GLES, Cairo/Pango,
FreeType/HarfBuzz/Fontconfig, GLib/GIO, xkbcommon, libwebp, libcurl, libsecret,
nlohmann/json and stb (including `stb_image_resize2.h`). Install the Wayland
scanner and protocol development files too. These are not GTK or Qt widgets.

```sh
meson setup build --buildtype=release --prefix=/usr/local
meson compile -C build
meson test -C build --print-errorlogs
meson install -C build
```

For development with the pinned Nix dependencies:

```sh
nix develop path:.
meson setup build --buildtype=debugoptimized
meson compile -C build
./build/ballpaper
```

The Nix package includes runtime paths for mpvpaper, FFmpeg and Hellwal. Other
packaging must put these helpers on `PATH`. Image browsing/rendering works
without them; videos need mpvpaper and FFmpeg, and colour generation needs
Hellwal 1.0.9 or newer. Clipboard paste uses `wl-paste` from wl-clipboard; source links use
`xdg-open`. The Nix package uses headless FFmpeg to avoid SDL player dependencies.
`ballpaper-helper` is an internal launcher and must be installed beside
the executables. It ensures supervised helpers die if their owning process dies.

The native UI library is vendored at a pinned revision from Noctalia. No sibling
checkout or installed shell is needed to build or run Ballpaper. Original Ballpaper
code is MIT licensed; see [THIRD_PARTY.md](THIRD_PARTY.md) for source ancestry,
asset notices and the separately distributed helpers' licences.

## Validation and remaining work

```sh
nix develop path:. --command meson test -C build --print-errorlogs
nix develop path:. --command python3 tests/integration.py
nix develop path:. --command python3 tests/slices.py
nix develop path:. --command python3 tests/gallery.py
nix develop path:. --command python3 tests/layer_views.py
nix develop path:. --command python3 tests/selector_profiles.py
nix develop path:. --command python3 tests/grid_scroll.py
nix develop path:. --command python3 tests/picker_transitions.py
nix develop path:. --command python3 tests/picker_departure.py
nix develop path:. --command python3 tests/departure_settings.py
nix develop path:. --command python3 tests/theme_follow.py
# Optional: requires the native Noctalia shell on PATH.
nix develop path:. --command python3 tests/noctalia_theme.py
nix develop path:. --command python3 tests/libraries.py
nix develop path:. --command python3 tests/usability.py
nix develop path:. --command python3 tests/appearance.py
nix develop path:. --command python3 tests/transitions.py
nix develop path:. --command python3 tests/transitions.py --community
nix develop path:. --command python3 tests/sand_collapse.py
nix develop path:. --command python3 tests/integration.py --online
```

The integration test creates its own headless compositor and temporary state;
it does not connect to the user's desktop. It covers two outputs, rotation and
fractional scale, pixel output, load failures, reconnect/restart restoration,
video frames and controls, real Hellwal template output, picker interaction and
small-window screenshots. The optional online run tests real Wallhaven search,
thumbnail loading, download and application. Reports and screenshots are printed
under `/tmp/ballpaper-integration-*`. Set `BALLPAPER_TEST_BIN` to an installed package
bin directory to test it instead of `build/`. `tests/compositors.py` accepts
explicit target-compositor binaries for private Umbriel/Niri/Hyprland sessions.

Umbriel and Niri have also passed isolated image, video playback/control and
picker smoke checks, including the installed package. The fullscreen layer also
passes isolated Umbriel and Niri pixel, hover/click, keyboard, cancellation and
output-targeting checks. Hyprland
needs the planned VM/manual run: the nested test compositor failed during its
own backend startup. The tested package closure contains no GTK or Qt libraries. Multi-GPU, suspend/resume and real audio routing remain
manual checks. Synthetic video tests do not prove codec or hardware-decoder
coverage.

Wallpaper Engine scenes/properties, Workshop discovery, calendar-based schedules,
richer metadata/favourites, colour preset management,
advanced effects and broader transition support remain work to do. The current
preview is not full skwd parity. See [scene-renderer evaluation](docs/SCENES.md)
for the dependency and compatibility work needed before enabling scenes.
