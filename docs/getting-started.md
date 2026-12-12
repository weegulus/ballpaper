# Your first wallpaper

## Choose a library

Launch Ballpaper inside your Wayland session:

```sh
ballpaper --directory "$HOME/Pictures/Wallpapers"
```

The directory is browsed recursively. Choose **Folder…** or press **Ctrl+L**
to edit the folder path, then choose **Open** (or press Enter). **Cancel** keeps
the current library. **Open** immediately saves the default folder for both the
app and `ballpaper --layer`; `~/Pictures/Wallpapers` is accepted. The command-line
`--directory` option overrides it for that launch only. Press **Ctrl+F** to search
filenames. Use a folder you can read; your original images stay in place.

## Browse and apply

Hover or use the arrow keys, **Z/X**, or mouse wheel to browse. Wheel bursts settle
promptly when you stop scrolling. **Space** previews the
whole image; **Escape** returns to the picker. Click or press **Enter** to apply.
Choose an output in the picker when you want to change only one display.

The library starts in Wall view. Open the **View** menu to choose another layout.
The eight layouts are Slices, Depth, Wall, Hex, Sandy, Hand, Collection and Fan.
Press **1–8** to select a layout or **G/Tab** to cycle. Your selected wallpaper,
search and display target stay selected when you switch.

The app starts in a regular window. **F11** toggles fullscreen;
`--layer` opens the fullscreen wallpaper selector.
Launching the app again activates its existing window; `--settings`, `--appearance`
and `--effects` open the requested page there. The layer picker remains separate.
Focus requests use Wayland activation and respect your compositor's focus policy.
Closing the picker leaves the wallpaper daemon running.

## A quick desktop picker

```sh
ballpaper --layer
ballpaper --layer --view fan
```

The layer shows wallpaper cards over your desktop. Click or press Enter to apply
and close; Escape cancels. Add `--output DP-1` to choose a particular output.
Bind `ballpaper --layer` to a shortcut in your compositor for quick access.
Pressing the shortcut again while the picker is open leaves that picker in place.

## Make it yours

Use the persistent sidebar to open **Layer picker**, **Appearance**, **Effects**,
or **Colours**. These shortcuts also work:

| Shortcut | Page | What it changes |
| --- | --- | --- |
| F2 | Layer picker | Layout and per-layout styling |
| F3 | Appearance | Glass, frosting and app background opacity |
| F4 | Effects | Browse, import and preview image effects |
| C | Colours | Hellwal palette generation and editing |
| B | Buckets | Wallpaper collections and membership |
| W | Wallhaven | Discovery, searches, collections and account settings |

Scroll long pages with the wheel, touchpad, scrollbar or Page Up/Down. The sidebar,
page tabs and bottom actions stay in place. Use each settings page's **Save**
control to keep your changes. Bucket edits save immediately.

**Layer picker** shows a library of layouts. Choose a card, then drag within its
miniature screen to adjust position, height, size or angle. The remaining settings
have descriptions; **Fine controls** opens exact numbers when needed.
Depth, Sandy, Hand and Collection have **Selected card (orange)** controls below
the departure settings. **Card preview** offers **Match cards**, **Free size**, or
**Fixed aspect ratio**. Free size shows width and height sliders; Fixed aspect ratio
shows a ratio dropdown and one proportional size slider. Normal cards keep their
proportions locked unless **Independent width & height** is selected.
Choose **Save** to keep the layout.
For Fan, **Place focus** sets the origin and **Aim fan** points it toward any
spot in the miniature. **Fan opening** independently controls how wide it spreads.
Border colours have a visual picker. Check **Use theme colour** to select a
colour that follows the saved Ballpaper palette, or leave it unchecked for a
fixed custom colour. Hex input remains optional.

In **Appearance → Sidebar logo**, choose a logo preview or **Letter B**, then
click **Save** to update the sidebar and your desktop launcher. **Letter B**
restores Ballpaper's original launcher icon.

To match Noctalia, start the shell, open **Appearance**, scroll to **Colour source**,
choose **Noctalia**, and **Save**. Ballpaper connects automatically and follows its
application palette and light/dark mode. Use **Connect / refresh Noctalia** if the
shell was unavailable. **Built-in** restores Ballpaper's original colours.
Theme-linked borders follow the saved source.

**Effects** shows searchable preview cards. Hover to play a preview, select a card
to edit it, or use **Hide** and **Add effects** to organise your library.
Role tags distinguish Departure, Expansion and Automatic swap.
In a layer picker, choose departure and expansion independently and use
**Preview mix** before saving. Both motions finish before the fullscreen hold
and window reveal. The chosen wallpaper stays intact throughout. Wallpaper
transitions play behind windows for automated swaps, and above the app for
Library and Wallhaven selections before revealing your windows again.
Choose the app's effect through **Library / Wallhaven → Effect**. Its duration,
direction and window-reveal timing save immediately, separately from
**Schedule → Swap transition**. Each scheduled bucket supports
a fixed interval or random range, entered as hours, minutes and seconds.
**Import effect…** accepts custom JSON/GLSL files; see [custom effects](custom-effects.md).

Previewing a transition does not apply a wallpaper. Palette generation previews colours;
**Colours → Theme targets** chooses Noctalia or Hellwal templates, and **Apply
now** exports the palette. Follow wallpaper changes is also configured there.
Enable **Saved Noctalia palettes** there to restore the palette saved on each
Noctalia wallpaper favourite; images without one keep the active palette.

To tune an image itself, select it and open **Colours → Image** (or press **I**).
Try automatic theme-accent matching, then refine hue, saturation, brightness and
contrast. **Show original** compares the preview. **Save & apply** keeps the edits
for that image and selects it as your wallpaper without rewriting the image file.

See the [complete usage guide](../README.md) for individual layout controls,
keyboard shortcuts, video playback and the command-line interface.

## Explore Wallhaven

**Wallhaven → Discover** offers Latest, Toplist, Random and Most favourited.
**Match my display** sets a minimum resolution before opening Search. In
**Search**, choose categories, ratings, colour, resolution, aspect ratio and
sorting. SFW is the default. Name and save a search to reuse it from **Saved**.

Results use the same gallery layouts, effect selector and apply controls as
Library. **Details** shows wallpaper metadata, colours and tags, with **More like
this**, uploader browsing, source links and **Add to bucket…**.

Under **Collections**, enter a username or paste a Wallhaven collection URL.
Public collections need no account. To browse your own private collections, use
**Account** to enter your username and API key. Keys are stored in the desktop
keyring; Ballpaper does not store your Wallhaven password. **Use account filters**
copies your browsing preferences into Search. Wallhaven applies account blacklists
to authenticated searches.

Choose **Link to bucket…** on a collection or saved search, or begin with
**Buckets → Link Wallhaven…**. This uses the existing bucket chooser and New bucket
editor. Select how many wallpapers to keep (120 by default); the daemon refreshes
the source hourly. Bucket cards show cached counts, refresh status, **Refresh**
and **Unlink**. Downloads remain available offline and are kept when unlinked.
Use the existing Schedule page to rotate the bucket. Collection edits and
favouriting still happen on Wallhaven's website.

## Stop wallpapers

```sh
ballpaperctl stop
```

This clears saved assignments but leaves the service available. Closing the picker
does not stop wallpapers. Terminating the daemon preserves its saved assignments,
which it restores next time it starts. Ballpaper does not change login autostart
configuration or terminate other wallpaper applications.

## Group wallpapers and rotate them

In **Buckets**, create a collection and use **Add files…** to select images in the
desktop's file chooser. To choose existing library images, use **Select from Library**.
Library's **Select** mode has visible checkboxes, Select all and Add to bucket controls.
The same wallpaper can be in several buckets. Activate a bucket to filter Library
and the layer picker. **All wallpapers** is always available.

Open **Schedule** to set each bucket's interval and shuffle or sorting order.
Choose seconds, minutes, hours or days. Zero means off. Open **Workspaces** to
assign a bucket or choose a fixed image for each Umbriel workspace. Assignments
follow workspace moves between displays. Use named workspaces, including globally
named numbers, for assignments that persist across compositor restarts.

See the [complete bucket guide](../README.md#buckets-workspaces-and-automatic-rotation)
for workspace identity, commands and timer details.
