# Ballpaper

A standalone native Wayland wallpaper application, based on the product and
interaction design of **[skwd-wall by liixini](https://github.com/liixini/skwd-wall)**.
Ballpaper targets Umbriel, Niri and Hyprland. It runs inside an existing session;
there is no compositor fork, Noctalia service or replacement session to launch.

This is a working development preview.

![Ballpaper Library in Slices view with a fjord selected between narrow wallpaper previews](website/assets/screenshots/view-slices.webp)

[Compare all nine layouts](https://ballpaper.dev/#layouts) · [Wallpaper credits](website/assets/screenshots/CREDITS.md)

The `feat/skwd-wall-parity` branch adds library metadata and smart filters,
conditional schedules, display history/locks, Bing and YouTube discovery, image
effect stacks, saved palettes, playback policies, workspace providers and look
packs. See the [feature ledger and review guide](docs/skwd-parity.md) for usage,
validation and the remaining upstream gaps.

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

`ballpaper` opens **Library**, with tabs for **Local**, **Wallhaven**, **Bing Daily**
and **YouTube**. The three online sources are off until you turn them on in
**App Settings → Online sources**. **Displays** opens **Current Displays**, with a preview and
**Additional Settings** for each wallpaper. **Display Controls** has previews,
wallpaper history and rotation locks, while **Video Wallpaper** holds audio and
battery preferences. **Theme colours**, **Picker Styles**,
**Transitions** and **App Settings** are in the sidebar. Use **Back** or
**Alt+Left** to leave a settings page or editor.
Choose **Folder…** to browse folders, or press **Ctrl+L** to enter a path and choose
**Open**. This saves the default folder for both the app and `ballpaper --layer`.
Paths starting with `~/` work too. `--directory` is a temporary launch override.

Long forms and the effect catalogue scroll with the wheel, touchpad, scrollbar,
or **Page Up/Down**. Headers and footer actions remain visible at 720×540.
Picker Styles opens a library of nine illustrated layouts. Switch style from its
card, or customise one beside a live preview: drag the preview to change position,
height, card size or angle, and fine-tune the rest with labelled sliders.
Theme colours has **Palette**, **Theme updates** and **Image adjustments** tabs.
**Transitions** has **My effects** and **Preview & timing** tabs.

In **Library → YouTube**, search or paste a video URL, select a result,
and choose **Download + set**. New downloads default to 1080p; the resolution
menu also offers 720p and 4K. Existing downloads are reused. Downloaded videos
loop automatically and expose pause, mute and volume controls on the same page.
Your wallpaper schedule can replace a video before it finishes. **Set & lock rotation**
applies the selected video and locks automatic changes on the selected displays;
use the lock button in **Displays → Display Controls** to allow scheduled changes again.
**Transition settings…** opens a dialog over the gallery for the effect, duration
and window timing used when you apply a wallpaper. Scheduled changes have their
own transition settings.
**My effects** is a searchable library with hover
previews; **Add effects** restores removed cards, and **Import effect…** adds
custom JSON/GLSL transitions. See [custom effects](docs/custom-effects.md).

Use **Filters** to narrow the local gallery and **Details** to inspect a selected
wallpaper. **Sort** on the Library toolbar (also in Filters) orders the gallery by
bucket order, name A–Z or Z–A, **Random**, last or first modified, or file size.
The fullscreen picker (`--layer`) uses the same order and opens on its first
wallpaper; Random reshuffles each time the layer opens and stays put in the Library
until the app restarts. Right-click a gallery image for details and favourite/download actions.
The menu keeps that image selected while you move the pointer. **Displays →
Current Displays** opens previews and save actions for each
display, including cached images supplied by schedules. It uses the displayed
image's bucket folder, independently of the Library's active bucket. Refresh
the view to see subsequent wallpaper changes. The heart adds or removes a
favourite. In **Additional Settings**, edit tags and notes and use **Shift+Enter**
to add a line to notes.

The library starts with **Wall** unless you have saved another view. It has nine
interchangeable views. Use the number keys below to try them with the same
wallpaper selected.

| Key | View | Layout |
| --- | --- | --- |
| 1 | Slices | Expanding slice carousel with an adjustable angle |
| 2 | Depth | Perspective stack with distance and opacity falloff |
| 3 | Wall | Scrolling rectangular grid |
| 4 | Hex | Scrolling honeycomb with hexagonal hit areas |
| 5 | Sandy | Wallpaper cards orbiting a ring of sand particles |
| 6 | Hand | Overlapping cards fanned around the selection |
| 7 | Collection | Tilted, layered wallpaper spread |
| 8 | Fan | Tapered wallpaper cards radiating from a shared focal point |
| 9 | Globe (prototype) | Wallpapers on a sphere you can spin in any direction and zoom |

![Wall view with a grid of local wallpapers and the selected fjord outlined in the bottom row](website/assets/screenshots/view-wall.webp)

Choose from the **View** menu, use **1–9**, or press **G/Tab** to cycle. Switching keeps the
selected wallpaper, search and display target. The last view is saved in
`~/.config/ballpaper/picker.toml`. `ballpaper --view depth` chooses a view on launch;
other IDs are `slices`, `wall` (or `grid`), `hex`, `sandy`, `hand`, `collection`, `fan`, `globe`.

Click a card to apply it. When browsing with the arrow keys, wheel or **Z/X**,
choose **Set wallpaper** or press **Enter** to apply the selected card. Use the
display and fit menus to control where and how it appears. **Space** or **Preview**
shows the whole selected image. **Escape** returns to the gallery.
Cards include photo/video badges, selection marks and hover colour samples from
the actual image. Videos use poster previews; applying plays the video on the
desktop, with Pause/Mute/Volume controls in the picker. Broken thumbnails show an
error mark while other cards remain usable. Image decoding and the cache are
bounded to nearby cards, and settled layouts do not animate while idle.

Wall and Hex scroll smoothly by rows with the wheel or touchpad. Scrolling stops
at the start/end of the library rather than wrapping. Nearby rows are prefetched,
and grid thumbnails are sized for their cells in physical pixels, including display scaling.
Local still images use the shared desktop cache in `~/.cache/thumbnails`, compatible
with Rummage and other freedesktop thumbnail generators. Ballpaper validates each entry's
source URI, modification time and file size when present, and reuses a larger cached tier
instead of decoding the original again. Entries it writes also record nanosecond timestamps.

**App Settings → Thumbnail cache → Build now** prepares **256px** previews, using all
but one CPU core at low priority (fewer when memory is short). Visible cards request
128/256/512/1024px tiers according to their coverage; large cards retain their small preview
while a sharper image loads. The fullscreen Slices view can request still larger images
on demand. Only the globe builds a library-wide tiny atlas for its tiles and grouping.
While sorting is Random, `ballpaperd` warms 256px previews in the background at idle
CPU and I/O priority.

Manual builds have **no byte cap** and prepare the whole collection unless cancelled
or a file fails. Background warm-up runs may write up to **192 MiB of new thumbnails**
each. This is a per-run allowance, not a limit on the shared desktop cache. Ballpaper never scans that shared
cache for a quota or evicts other applications' entries. Existing private thumbnails
are reused during migration. Square crops, provider previews and video posters keep
using Ballpaper's private WebP cache; image adjustments are applied after reading the
unedited thumbnail and never alter the shared pixels. Original wallpapers are untouched.

JPEG thumbnails decode at a reduced resolution before their final resize; WebP
thumbnails also use decoder scaling. Full-resolution images and square JPEG crops
keep their existing decoding path. Build time depends on source dimensions,
formats and CPU capacity as well as the number of wallpapers. See [the thumbnail pipeline and benchmark](docs/thumbnail-pipeline.md) for details.
Detailed stage and CPU profiling remains available through the developer benchmarks
described in the pipeline notes. Normal app runs do not collect or save these reports.


The app starts in a normal window. **F11** or the expand/restore button toggles
fullscreen; all layouts support the 720×540 minimum size. `--windowed` remains
accepted for existing launch commands. `--layer` opens the fullscreen selector.
Launching Ballpaper again activates the existing app window. Settings, Effects,
directory and view arguments are forwarded to that window; a plain launch keeps
your current page. The layer picker can run alongside it.

### Wallpaper-only layer

All nine layouts are also available as a wallpaper-only layer on the active display.
Selections apply to all connected displays by default. Use `--output NAME` to
open the picker on that display and apply only there:

```sh
nix run path:. -- --layer
# Launch a specific layout for this invocation:
nix run path:. -- --layer --view hand
# Choose a specific display or folder:
nix run path:. -- --layer --output DP-1 --directory "$HOME/Pictures/Wallpapers"
```

Open **Picker Styles** in the app (or press **F2**, or run `ballpaper --settings`).
Choose **Use** on Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan or Globe
for your usual `ballpaper --layer` hotkey, or **Customise** to arrange it first. **1–9** or **G/Tab** switches and remembers the
layout for the displayed bucket without applying a wallpaper. `--view` overrides
the saved choice for that invocation. Hover/arrows/wheel browse; click/Enter
applies and closes; Escape cancels. The layer has no toolbar, badges or labels.
Only one layer picker opens per session. Running `ballpaper --layer` again while
it is open leaves the existing picker in place; close it before changing launch options.

![Hand layout in the fullscreen picker with overlapping wallpaper cards above the desktop](website/assets/screenshots/layer-hand.webp)

The library marks the style **In use**. **Use** on another card switches the
fullscreen picker and the Library to it straight away, replacing any style the
current bucket had of its own. **Customise** (or **1–9**) opens its editor, where
every layout has its **own controls and saved style**. A card also shows how many
buckets have chosen that style for themselves.

The editor keeps a **Live preview** beside three tabs. It uses the display's aspect
ratio and the picker's layout geometry, including corners and borders, and marks the
selected wallpaper in orange. **Save** keeps your changes to the style in use. For
any other style that button reads **Save & use**, or **Use this** when nothing has
changed, and also switches to it. **Save & try** saves and shows the style in the
real fullscreen picker without switching.

- **Layout** places and sizes the picker. Choose what dragging the preview changes:
  **Position** (or **Fan centre**), **Height**, **Card size**, **Angle**, and
  **Ring size** for Sandy, or **Aim** and **Fan opening** for Fan. A full-height
  picker has to be made shorter before it can move.
- **Appearance** has corners and borders.
- **Animation** plays the picker's closing animation in the preview; **Replay** or
  **Space** runs it again.

![Fan layout editor with a live preview beside the controls for the fan centre, aim and opening](website/assets/screenshots/fan-layout.webp)

Every setting has a short description, and an arrow that returns it to its default
once changed. **Reset** restores the whole style, on every tab, and **Revert**
returns to your last save. Up and Down move through the settings, across tabs;
Left and Right change the highlighted one. Leaving or closing with unsaved changes
offers **Cancel**, **Don't Save** and **Save**, which keeps them without switching
style. Escape returns to the style library before returning to wallpapers.

If `layer.toml` cannot be read, the page says why and saves nothing over it until
the file is fixed.

Depth, Sandy, Hand and Collection also have a **Selected wallpaper** card, where
**Selected size** offers **Same as other cards**, **Custom size** and **Fixed
shape**. Custom size exposes width and height sliders. Fixed shape offers a ratio
dropdown and one slider that scales both dimensions together. Ratios include Match
display, 16:9, 16:10, 21:9, 4:3, 3:2, 1:1 and 9:16.
Unselected cards also use one size slider and keep their proportions by default;
choose **Separate width & height** to expose both dimensions.
Hand's width runs along its chosen edge. Save the style to keep these settings.
Existing profiles retain their saved dimensions. Dropdowns support arrows, Enter
and Escape.

**Border colour** opens a visual shade/saturation square and
hue strip. Hex input is optional. Check **Use theme colour** and choose Primary,
Secondary, Tertiary, Outline, Text or Surface to follow the saved Ballpaper theme.
These are the same semantic colours exported to Noctalia. Linked borders update
when the saved palette changes, including in an open layer picker. Without a
saved palette, the app uses its default theme colours. Unchecking restores your
custom colour; old profiles keep their existing custom borders. Choose **Use
colour**, then save the style.

| Layout | Controls in addition to its own height, position and borders |
| --- | --- |
| Slices | Gap, slice angle, corner radius |
| Depth | Card width/height, spacing, perspective angle, depth falloff, corners |
| Wall | Rows, columns, cell gap, corners |
| Hex | Rows, columns, cell gap; hexagonal outlines |
| Sandy | Card width/height, ring width/height, card tilt, corners |
| Hand | Card width/height, spacing, curve angle, top/bottom/left/right edge, corners |
| Collection | Card width/height, spacing, tilt, corners |
| Fan | Spread, aim angle, wallpaper count, gap, screen edge, horizontal and vertical position, centre opening |
| Globe | Tile seams |

Choose the effect, duration and direction under **Automation → Swap transition**
to configure scheduled wallpaper rotation. **Transition settings…** in the Library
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

**Browse** opens the unified library filtered to the role. The **Animation** tab plays
the complete combination over a mock desktop without applying a wallpaper or
saving settings. **Save** keeps the current picker's choices; **Save & try**
opens the real layer. **Reset** affects only that picker. Escape during movement
restores the picker without changing the wallpaper; installation errors also
restore the picker. These animations apply to still wallpapers; video playback
is unchanged.

Effects process Ballpaper's pixels only. Transparent holes reveal the actual
live windows and desktop beneath; they do not distort those applications.
No compositor shader extensions or Umbriel-specific API is used.

**Frozen desktop frost** is an optional backdrop for every fullscreen picker.
It defaults to **Off**, including for existing configurations. Enable it under
**Picker Styles → Customise → Appearance → Desktop backdrop · all pickers**, then
save. Alternatively, set `desktop_frost = true` at the top level of
`~/.config/ballpaper/layer.toml`. It does not affect the Library window.

When enabled, Ballpaper captures the desktop before showing picker content,
without the cursor, then blurs and darkens it with its own GLSL. The image stays
frozen until the picker closes; no capture or blur runs continuously. Captures
stay in memory and are discarded on exit. Switching picker layouts reuses the
same image. Importing a look pack preserves your local opt-in choice.

This currently requires the Wayland `wlr-screencopy` capture protocol, not native
compositor blur or custom effects. If capture is unavailable, fails, or exceeds
250 ms, the normal transparent picker opens instead. With automatic output
placement, candidate outputs are captured before mapping; only the selected
output is retained. An explicit `--output` captures only that output. Startup
capture and shader preparation timings are printed to the terminal; preparation
is CPU submission time, not a GPU timer.


**Reset** restores only the style being edited. Wall and Hex default to a
full-screen multi-row grid, independently of the Slices band. Depth and Sandy
start with larger cards. Sandy keeps a complete ring throughout rotation.
Existing Slices settings are preserved when upgrading; other layouts start with
their own defaults.

**Globe** is prototype layout **9** (`ballpaper --layer --view globe`). Wallpapers
cover a large shaded sphere. Drag with the left mouse button in any direction, or
use the arrow keys; hold two to roll diagonally. The wheel also rotates it;
**Ctrl**+wheel, **+** and **-** zoom. Release after a drag to stop; click a wallpaper to apply it, or press **Enter**
to apply the highlighted tile nearest the centre after keyboard rotation. **Escape**
cancels. The Library's View menu also offers Globe; **Space** previews the selection.
The library is a wrapping grid seen through the sphere, so the tiles facing you are
always upright and undistorted, and only tiles near the rim are foreshortened.
Short libraries still repeat images to cover the sphere. Globe remains an
experimental picker layout.

Once the library has been scanned, moons orbit the Globe and filter it: colour
moons across the top, tag moons on the left, look-alike moons on the right, each
row under its own header. While the moons show, zooming magnifies the globe's
surface instead of growing the globe, so the moons stay where they are. A tag
moon is a user tag, an XMP keyword, a folder or a filename series, and shows its
name on hover. Click a moon to narrow the globe to it and click it again to drop
it; one moon per row can be active, and rows combine. **Backspace** clears every
moon. The wheel or a drag along a row slides moons that do not fit. Keywords are
read from embedded XMP and `.xmp` sidecars and are never written back.

![Globe in the Library with the blue moon selected to filter wallpapers by colour](website/assets/screenshots/view-globe-colour-filter.webp)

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

**Horizontal position** and **Vertical position** place that point. Values below 0%
or above 100% move it outside the canvas. **Screen edge** rotates the fan and its focus, while
**Spread** can limit it to a semicircle or a smaller arc if desired.
To aim from a corner, use **Fan centre** to set the origin, then **Aim**
and click or drag toward the opposite corner or any other point in the preview.
The arrow shows the centre direction. **Fan opening** changes the spread
independently; reduce it below 360° to see the fan's outer edges. The **Aim angle**
setting provides exact clockwise degrees from up. The aim is saved for both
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

Saving a style also keeps the current library folder. **Save & try** opens the
selector; Escape closes it and returns to settings. The selector has no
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

Library's **Multi-select** mode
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

Each desktop bucket also has a **Layer picker style** dropdown. Choose a layout or **Use
default** to follow the Picker Styles page. Layout shortcuts inside the picker save
to the bucket being displayed, including workspace-assigned buckets. **Use** on the
Picker Styles page sets that bucket back to **Use default**. Layout sizes
and appearance remain shared.

Open **Lock & Login** in the sidebar or under **Automation** to reserve
buckets, preview images and set [lock screen and login rules](docs/backgrounds.md).
The lock screen can prepare its next image after unlock. The login screen can
prepare one image per session. Both require separate opt-in.

**Automation → Rotation** configures desktop buckets, including All wallpapers.
Turn on **Same wallpaper on all displays** to use one wallpaper choice and one
timer across monitors, including shuffle and random intervals. It uses the active
bucket and temporarily suspends per-workspace assignments, preserving them for
when the switch is off. The switch is off by default, so existing schedules keep
their independent per-display choices. Paused or stopped displays stay unchanged;
resuming them rejoins the shared selection. **Next now** advances the shared
selection for all unpaused displays. A manual apply to all displays restarts the
shared wait; an explicit single-display apply lasts until the next shared change.

![Automation in the Rotation tab with bucket timers above the swap transition controls](website/assets/screenshots/automation.webp)

Each card under **Bucket Timers** uses either **Every**, a fixed wait in seconds, or
**Randomised time**, a range, chosen from the **Shuffle Rules** dropdown. Random timing
draws a new wait between the minimum and maximum after each wallpaper change.
The chosen wait survives polling and service restarts. **Off** preserves the
saved times.
The **Swap transition** controls set the effect, duration and direction
for desktop schedules. **Preview…** opens the effect library.
**Set shuffle style** offers random without repeats, alphabetical, last or oldest
modified, and the order wallpapers were added to the bucket.
**Pause all** (or **Resume all**) and **Next now** control the service on all displays;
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

Open **App Settings**, press **F3**, or run `ballpaper --appearance`.
From the fullscreen slice selector, F3 closes the layer and opens App Settings.
F2 opens Picker Styles. Glass buttons are translucent,
with rounded rims and crisp text. Switch **Button finish** to **Flat** if preferred.
The chosen option in a group fills with the palette's secondary colour in either finish.

![App Settings with glass and transparency controls above the colour source and online sources](website/assets/screenshots/app-settings.webp)

**Background opacity** controls the panel tint over the desktop. Ballpaper does
not draw an image behind its controls. Old app backdrop settings are ignored;
saving appearance removes them while preserving opacity and other settings.

**Colour source → Noctalia** makes Ballpaper follow Noctalia's application palette
and resolved light/dark mode. Start native Noctalia, select **Noctalia**, then
**Save**. Selection connects automatically; **Connect / refresh** retries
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
Manage exports under **Theme colours → Theme updates**.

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

Open **Transitions**, press **F4** in the app or selector, or run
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

![Preview and timing tab with a wallpaper preview below the transition controls](website/assets/screenshots/transitions-preview-timing.webp)

The effect library also includes three **skwd Studio** transitions from the
[reference animation](https://github.com/user-attachments/assets/5c082aa5-d946-4b7d-b613-488ee1afcb64):
**Sunlit arcade** (camera movement through lit columns), **Spinning slats**
(configurable page rotation with slower individual slats), and **Photo cutout** (a configurable mask,
monochrome stage and colour reveal). Click the effect name to return to the library, or use
the adjacent arrows / E to cycle effects. Choosing a Studio effect loads its
original timing: 3.1 seconds for Arcade, 3.4 seconds for Slats/Cutout; duration
remains editable. These effects follow their own choreography rather than the
Slide/Wipe direction control. They use adapted MIT-licensed skwd shaders and
lighting resources, with attribution in `THIRD_PARTY.md`; no Rust is required.

Spinning slats has a **Page turns** slider in the transition editor and in
**Picker Styles → Animation** for slat expansion. One turn means 180°; the default
2 gives one full revolution. Choose 0–8 without changing the individual slat spin.

Photo cutout defaults to Diamond, with Scalloped, Circle, Polygon and Star also available; polygons
and stars have an adjustable 3–12 side/point count. **Particle swarm** is a new
4.2-second effect: particles lift from concentrated accent/highlight regions,
multiply into a swirling storm that obscures the page, change colour and gather
at the incoming image's highlight points. The new image emerges as the storm
coalesces. Save in the effect
editor retains the cutout controls and duration for automatic rotation.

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
`$XDG_CONFIG_HOME/ballpaper/transitions.toml`. Automation also offers a random effect
from all enabled wallpaper effects or a custom set. Random choices use each effect’s
default timing and direction; shared displays receive the same effect. **Revert** restores the last save;
**Reset** previews the original 300 ms crossfade. Previewing and saving never
apply a wallpaper or start desktop rotation. The preview hold time is only for
the app. Automatic rotation reads the saved effect, direction and duration
without a daemon restart and animates behind open windows. Library and Wallhaven
selections use the settings from the **Transition settings…** dialog, stored in
`$XDG_CONFIG_HOME/ballpaper/library-transitions.toml`, play above the app, then
reveal your windows. Neither action changes the other's saved settings.
`ballpaperctl apply` installs directly without playing a swap effect.

In **Transition settings…** in the Library, **Window reveal starts** chooses when the
app returns during the transition (0–100%, default 70%). **Window fade duration**
controls that reveal (100–5000 ms, default 900 ms). **Reset window timing** restores
these two defaults without changing the selected effect. The separate **Fullscreen picker fade** applies after departure, expansion, fullscreen hold and wallpaper
installation in `--layer`. Effects previews stay inside the app.

The app preview and desktop use the same native GPU renderer. This first set
supports image-to-image transitions; videos are excluded from the effect
preview, and image/video handoffs retain their existing cut behaviour.

## Available in this preview

- Eight native shader picker views, folder selection by path, recursive local
  browsing, asynchronous thumbnails, name search, hover and keyboard navigation.
- PNG, JPEG and WebP images, per-display assignments, cover/contain/stretch/centre
  fitting, a unified, role-tagged effect library, reconnect handling and restart restoration.
- Local MP4, MKV, WebM, MOV and M4V video, plus GIF/APNG animation, decoded directly by **FFmpeg in ballpaperd**;
  shared decoding and YUV textures across displays, looping, thumbnails, per-display
  pause/resume, mute and volume. Videos start
  muted. Image/video handoffs do not yet crossfade.
- Wallhaven discovery, filters, saved searches, public/private collections and
  keyring-backed accounts. Collections and searches can supply linked buckets,
  refreshed hourly with offline retention. SFW is the default. Results use the
  existing gallery, effects and bucket controls; Details offers tags, related
  wallpapers and uploader browsing. **Automation → Add Wallhaven Source**
  sets up rotation from the app cache. **Download** or **Favourite & keep** saves
  a permanent copy directly into the bucket's linked folder. Choose a different
  destination in **Buckets → Choose download folder…** or a global default in
  **Wallhaven → Downloads** (otherwise `Library/Wallhaven/`). Each download has a
  `.source.json` companion containing its source links. Wallpaper artwork retains
  its original rights; it is not covered by Ballpaper's MIT licence.
- Ten bundled native colour schemes, an interactive desktop/terminal theme editor,
  independent dark/light variants, reversible adjustments and a comparison divider.
  Portable named themes and wallpaper associations work without Noctalia or Hellwal.
  One-time Noctalia import/export and optional Noctalia/Hellwal application targets
  are described in [Portable themes](PORTABLE_THEMES.md).
- JSON command-line control, bounded image decoding, failed-load recovery,
  atomic private state files and cancellation of helper work on shutdown.

Keyboard: **Ctrl+L** edits the folder, **Ctrl+F** searches, **arrows** select,
**Enter** applies, **1–9/G** switches gallery layout, **Space** previews,
**F11** toggles fullscreen, **C** opens Colours, **W** opens
Wallhaven and **Ctrl+A/Ctrl+V** replaces or pastes text in editable fields. **Escape** dismisses the current editor/view or closes the picker.
Wallhaven searches run on Enter. In Colours, **Page Up/Down** scrolls the palette,
**Enter** edits the selected role, **L** switches the editing variant, **G**
generates a new palette and **Ctrl+S** saves. **Ctrl+Z/Y** undo/redo edits. Click
preview components to inspect their roles; Page Up/Down reaches the controls.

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
ballpaperctl current
ballpaperctl current favorite DP-1
ballpaperctl current download DP-1
ballpaperctl stop DP-1

ballpaperctl colors generate /absolute/path/image.jpg m3-tonal-spot
ballpaperctl colors set primary '#b5c7ff'
ballpaperctl colors mode light
ballpaperctl colors show
ballpaperctl colors apply
```

Playback commands target all current displays when the output is omitted.

For `current favorite` and `current download`, omit the output only when one
display has a wallpaper; specify an output or a quoted `'*'` when several do.
These commands keep cached Wallhaven images in the assigned bucket's download
folder without changing the wallpaper. Local favourites stay in place.
Colour commands do not require
the wallpaper service. They read/write the same palette as the picker.

Hellwal templates belong in `$XDG_CONFIG_HOME/hellwal/templates/` (normally
`~/.config/hellwal/templates/`). For example, a file containing
`accent=#%%color4.hex%%` exports the edited colour to the same filename under
`$XDG_CACHE_HOME/hellwal/`. `%%wallpaper%%` retains the original wallpaper path.
Background aliases `color0`; foreground, cursor and border alias `color15`.
Hellwal remains optional. Native themes export their terminal ANSI slots using
this syntax; legacy ANSI edits stay linked to the corresponding terminal roles.
Additional Hellwal comfort-mode variables and Matugen template syntax are not
supported. Applications must be configured to consume the exported files.

### XDG wallpaper portal

To send a still image to your desktop's wallpaper portal, right-click it in the
Library and choose **Set via desktop portal…**, then **Desktop background**,
**Lock screen**, or **Both**. Online images are downloaded first. The desktop's
portal controls confirmation, display placement and supported targets; Ballpaper's
display selector, fit mode, effects and image adjustments do not affect this action.
An XDG wallpaper portal backend must be installed and selected for your session.
Keep an Access backend (such as `xdg-desktop-portal-gtk`) enabled too: the portal
frontend requires it for wallpaper permissions. Ballpaper supplies only Wallpaper.

```sh
ballpaperctl portal /path/to/image.jpg
ballpaperctl portal /path/to/image.jpg --set-on lockscreen
ballpaperctl portal /path/to/image.jpg --set-on both
```

Ballpaper also installs a D-Bus activated wallpaper backend, `ballpaper-portal`,
so other applications can set your desktop background through Ballpaper. Add this
entry to the `[preferred]` section of your session's portal configuration (usually
`~/.config/xdg-desktop-portal/portals.conf`, or the desktop-specific
`<desktop>-portals.conf` if your session uses one), preserving other entries:

```ini
[preferred]
org.freedesktop.impl.portal.Wallpaper=ballpaper
```

Log out and back in, or restart `xdg-desktop-portal.service` after installing and
configuring the backend. Its installed `share/dbus-1/services` and
`share/xdg-desktop-portal/portals` directories must be discoverable by the session.
On NixOS, add the Ballpaper package to `xdg.portal.extraPortals` and set
`xdg.portal.config.common."org.freedesktop.impl.portal.Wallpaper" = "ballpaper"`
(or the corresponding desktop-specific configuration). Ensure the session's
D-Bus activation environment includes `WAYLAND_DISPLAY` and `XDG_RUNTIME_DIR`.

The Ballpaper backend supports desktop backgrounds on all connected displays with
cover fit, and lock screen images through the portable background export. Configure
your locker and enable the lock screen target first; otherwise lock screen and both
requests fail before changing the desktop. See [lock screen and login backgrounds](docs/backgrounds.md)
for swaylock, Hyprlock, ReGreet, SDDM and optional Noctalia setup. Noctalia and Umbriel
are not required. Requested previews open a separate native confirmation
window; Cancel, Escape or closing it leaves the wallpaper unchanged. The window
does not yet attach to the requesting application's window. Requests without a
preview apply immediately. Concurrent requests receive a failure while the current
request is active. Imported images (up to 128 MiB) are preserved under
`$XDG_STATE_HOME/ballpaper/portal-wallpapers/` for restoration after the requesting
app exits. Old imported images are retained for wallpaper history.

The backend applies directly through `ballpaperd`, starting it when necessary.
Selecting Ballpaper as the backend therefore also lets Ballpaper's own portal
action work without recursively calling the portal. Native wallpaper application,
videos and scheduling continue to use `ballpaperd` directly.
The protocol follows the [XDG wallpaper portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.Wallpaper.html)
and [backend configuration](https://flatpak.github.io/xdg-desktop-portal/docs/configuration-file.html).

### Portable themes, Noctalia and automatic updates

See [Portable themes](PORTABLE_THEMES.md) for the complete editor, model,
import/export, migration and verification guide.

Open **Theme colours → Palette → Desktop** to compare light and dark versions
of the palette against your wallpaper. Use **Choose colours** to try another theme.

![Theme colours showing light and dark desktop previews side by side over the fjord](website/assets/screenshots/theme-colours.webp)

To copy your Noctalia wallpaper themes, open **Theme colours → Palette → Import / save →
Import from Noctalia**. This imports saved themes and their wallpaper
associations once; it does not require Noctalia to be running. You can also reach
this from **Theme updates → Import Noctalia themes…**.

**Theme updates** shows what will happen when the wallpaper changes. Choose
**Saved themes only** to restore associations while keeping colours for other images,
or **Match every wallpaper** to generate colours for images without a saved theme.
Select **Ballpaper app** and/or **Noctalia shell** to choose where updates appear.
**More options…** contains the fallback generation style, light/dark mode, Hellwal
templates and the legacy live-favourites integration. **Apply colours** applies
the current palette immediately.

```sh
ballpaperctl colors import-noctalia
ballpaperctl colors export-noctalia /path/to/bundle
ballpaperctl palettes bind /path/to/wallpaper.png
ballpaperctl colors targets ballpaper
ballpaperctl colors follow on
ballpaperctl colors style m3-content
```

Generation, editing and offline import/export work without either external theme
application. Ballpaper is the default application target; automatic generation is
off initially. Applying a wallpaper always restores its saved Ballpaper association,
including when the editor is closed. Previewing does not apply a theme. Obsolete
generation jobs are cancelled when another wallpaper succeeds.

Noctalia is an optional target: `colors apply noctalia` writes a uniquely named
custom palette and activates it through IPC. Noctalia's custom format derives some
shell roles from 15 fixed inputs; the portable bundle retains all roles exactly
and export reports edited-role limitations. The legacy `colors noctalia-saved on`
live-favourite option is retained separately and still requires running Noctalia.

`colors targets none` disables external application; bare `colors apply` then
applies to Ballpaper. `ballpaperctl status` reports theme job activity and failures.
Theme errors do not undo successful wallpaper changes.

### Adjusting an image to your theme

Select a still image and open **Theme colours → Image adjustments**, or press **I** in the Library.
Set **Enable Adjustment?** to **On** to preview hue, saturation, brightness and contrast edits.
Save remembers the setting for this image. Disabling adjustments keeps your
edits so you can enable them again later. If you leave with unsaved changes,
choose **Save**, **Don't Save** or **Cancel** to keep editing.
**Show original** compares against the source; **Reset adjustments** previews a
neutral edit and **Revert** returns to the saved settings.

![Image adjustments with the selected wallpaper above the colour and brightness sliders](website/assets/screenshots/theme-colours-adjustments.webp)

**Match a theme accent** shifts the image's dominant hue towards the selected
primary, secondary or tertiary colour and estimates saturation and brightness.
It is a starting point you can refine with the sliders. The source theme is shown
under the buttons: use **App Settings → Colour source → Noctalia** to match the
connected Noctalia palette, or save a Ballpaper palette in **Theme colours**. Nearly
neutral images need manual adjustment because there is no dominant hue to shift.

**Save** stores settings for the image; **Save & apply** also selects it as the
wallpaper. The original file is never rewritten. Settings live in
`~/.config/ballpaper/image-adjustments/` and apply to local library previews and
future wallpaper selections, including rotation and restart restoration.
**Export PNG** writes an edited copy beside the original. Adjustments support
still images only. Palette generation still samples the original image.

State lives in `$XDG_STATE_HOME/ballpaper/` (normally `~/.local/state/ballpaper/`).
`state.json` stores wallpaper assignments; `palette.json` stores both colour modes.
Cache files live in `$XDG_CACHE_HOME/ballpaper/` (normally `~/.cache/ballpaper/`).
The control socket is private to the user and keyed by `WAYLAND_DISPLAY` under
`XDG_RUNTIME_DIR`. `BALLPAPER_SOCKET` can override it for isolated tests.

## Build without Nix

Ballpaper uses C++23, Meson, Ninja, Wayland/EGL/GLES, Cairo/Pango,
FreeType/HarfBuzz/Fontconfig, GLib/GIO, xkbcommon, libwebp, libpng, libjpeg-turbo (>= 2.0), libcurl, libsecret,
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

Video playback links FFmpeg and PulseAudio directly; there is no external wallpaper
player. PulseAudio-compatible PipeWire servers are supported. The Nix package
includes FFmpeg tools for metadata/thumbnails, yt-dlp for YouTube discovery/downloads,
and optional Hellwal 1.0.9 or newer for its generation styles. The default colour
generator is bundled. Other packages need the external tools
on `PATH` for the corresponding features. Clipboard paste uses `wl-paste` from
wl-clipboard; source links use `xdg-open`. Nix uses headless FFmpeg to avoid SDL
player dependencies.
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
