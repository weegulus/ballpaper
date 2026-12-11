# Manual checks in the existing VM

The VM at `~/dev/vms` was inspected, not launched or reconfigured. Its writable
exchange share is visible as `~/Exchange` and `/mnt/exchange` inside the guest;
the host Nix store is mounted read-only. Its existing accounts are `umbriel`,
`niri` (Biri, the Niri fork) and `hypr`. Use the matching desktop session for each.

## Prepare on the host

From Ballpaper:

```sh
./scripts/prepare-vm
```

This builds the current Ballpaper package and writes launchers plus synthetic image
and video fixtures into `~/dev/vms/exchange/ballpaper-preview/`. The launchers point
to that exact Nix store build, so no guest installation or VM rebuild is needed.
It does not start the VM, change its compositor configs or touch its disk image.
The package's `result` symlink keeps the build reachable until replaced; prepare
again after a host garbage collection or a new build.

Launch the VM using its existing instructions. Its current `./vm` launcher also
refreshes Rummage; use the VM project's documented workflow. In each guest:

```sh
cd ~/Exchange/ballpaper-preview
./run-ballpaper --layer --directory "$PWD/library"
```

Open `./run-ballpaper --settings` and adjust band height/position, gaps, angle,
corner radius, border width and colour. Save, then try the layer. Verify the
settings survive closing/reopening the app and launching `./run-ballpaper --layer`
without a directory argument. Test both fullscreen and a narrow band.

Choose **Layout** in Selector settings and try each of the seven layouts. Also
test `./run-ballpaper --layer --view hand`, then 1–7/G to switch while retaining the
selected wallpaper. The layer must contain only wallpaper cards (plus Sandy's
particle ring), with no toolbar, badges or labels. Verify saved layout selection,
hover/click, Enter, held-key release and F2 settings handoff. Check desktop pixels
remain visible outside the configured band, including while cards animate.

In the app's Layer picker library, choose a card or press 1–8. Drag its position,
height, size and angle in the visual editor. Open Fine controls for exact values.
Change each layout's card/grid controls, Save, reopen and verify the changes.
Wall and Hex should initially fill the screen even if Slices uses a narrow band.
Change Depth's card size, perspective and corners; Sandy's card and ring sizes;
Hand's curve, spacing and all four screen edges; Collection's size and spacing.
Reset one layout and verify the others retain their settings. At 720×540 use the
wheel, touchpad, scrollbar or Page Up/Down to reach the remaining controls. Save & try layer
must show the chosen layout, and Escape must return to its settings.

Scroll Wall and Hex with single wheel notches, fast bursts and small touchpad
gestures. They should move smoothly by rows, stop at the library boundaries,
and reverse promptly without hover pulling the viewport back. Reopen each grid
to check thumbnail reuse. Set different Default transitions for two pickers in
Selector settings, then apply from each; verify the global Effects setting stays
unchanged. “Global setting” restores inheritance for an individual picker.

In layer mode, check that only wallpaper slices cover the configured band. Hover and
arrows/wheel should share one expanding selection that stays in the centre; Enter or click applies and
closes, while Escape closes without changing the wallpaper. Check that other
outputs stay unchanged. Omit `--layer` for the full library and colour editor.

For a foreground service log, close the picker and terminate only this user's
`ballpaperd`, then run `./run-ballpaperd` in a terminal before reopening the picker.
The `run-ballpaperctl` launcher controls the same guest session.

## Independence and appearance

The dedicated accounts normally run Noctalia as their wallpaper provider.
Disable that wallpaper provider for the test so it cannot cover Ballpaper. To test
with the shell entirely absent, stop Noctalia in the **guest** account (for
example `pkill -x noctalia`), and stop any guest `swaybg` you started. Logging
out and back in restores the account's normal startup. No host service should
be stopped.

Run `./run-ballpaper --directory "$PWD/library"` for the windowed main picker.
Use the tabs or 1–7 to check Slices, Depth, Wall, Hex, Sandy, Hand and Collection.
Switch views while a wallpaper is selected: selection, search and output target
should survive. Hover/arrows browse without applying; click/Enter applies.
Hold an arrow, release it, and check that movement settles promptly. Check Hex
corners do not activate a card and overlapping cards pick the visible front card.
Space previews the whole image; Escape returns. Videos show a poster and badge
until applied to the desktop. Reopen the picker and check the last view is restored.

Check all seven views at the guest's normal 1280×720 size. Press F11 to enter and
leave fullscreen, then resize smaller and larger.
Check the minimum 720×540 layout, text, clipped filenames,
selection borders, scrolling, keyboard input and clipboard paste. Try images
with spaces, non-Latin characters and long paths. There is no native folder
chooser yet: use Folder/Ctrl+L, paste a directory and press Enter.

## App glass and transparency

Press F3 for Appearance. Try the opacity slider at 0%, 50% and 100%; both the
sidebar and body should reveal the desktop consistently while labels, buttons
and wallpaper previews remain readable. Check glass/flat finishes and hover/press
feedback, then Save, close and reopen. Revert should restore the last saved values.
Resize to 720×540 and check that all controls remain accessible. Blur requires
compositor support/configuration for app ID `ballpaper`; transparency works without it.

## Checklist per compositor

Open `./run-ballpaper --effects --directory "$PWD/library"` (or F4 from the slicer).
Try all eight image effects, each direction for Slide/Wipe, short/long duration,
and separate hold times. The preview should use your library in sequence, wrap,
pause/resume, and skip unreadable files without changing the desktop. Save an
effect, close the app, then apply two images through the slicer and verify that
the desktop uses it. Reopen Effects and check the saved settings. Videos are
excluded from this image-transition preview.
Open the effect menu and choose Sunlit arcade, Spinning slats and Photo cutout.
Check the column fly-through, 3D slat rotation and scalloped monochrome/colour
reveal against the reference, first in the library preview and then on the desktop.
Studio selections load their original 3.1/3.4-second timing; check custom durations
as well. These effects have fixed choreography rather than a direction setting.

- Open the picker without changing the current background; only Set wallpaper
  should start the service/apply an assignment.
- Apply two different images. Verify the crossfade, fitting and output choice.
- Close the picker; the background must remain. Reopen, switch layout and search.
- Apply the video fixture. Confirm motion, pause/resume, mute and volume. The
  synthetic fixture has no audio; use an owned audio/video clip for actual
  speaker and audio-routing checks.
- Switch video → image and image → video. Confirm old helper surfaces disappear.
- Terminate/restart `ballpaperd`; confirm assignments and video controls restore.
  Reconnect a display and change scale/orientation where the VM permits it.
- Press C, generate colours, edit a role, switch light/dark, save and reopen.
  Add templates under the **guest's** `~/.config/hellwal/templates/`; Apply theme
  exports to `~/.cache/hellwal/` without running reload hooks. Verify edited
  colours appear in those files. With no templates, inspect the saved palette via `./run-ballpaperctl colors show`.
- Open Wallhaven, search and page results, apply an image and verify the download
  and `.source.json` attribution file in the chosen library's `Wallhaven/` folder.
- Try a corrupt file or unavailable helper. The service should report an error
  and retain the previous working assignment.
- Test logout, suspend/resume, GPU acceleration and video audio on real sessions.
  Those behaviours are not established by the automated headless tests.

Record the compositor version, window/output size, scale, graphics mode, selected
media, exact action and the `run-ballpaperctl status` JSON for any failure.
Hyprland is the highest-priority manual compatibility check: its isolated nested
compositor failed during backend startup before Ballpaper could be exercised.

## Cleanup

```sh
./run-ballpaperctl stop
pkill -x ballpaperd
```

This clears Ballpaper's saved assignments and stops its guest service. The preview
launchers/fixtures can simply be removed from the exchange share. Existing VM
configuration and unrelated application state are not changed by preparation.
