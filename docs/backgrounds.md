# Lock screen and login backgrounds

Ballpaper exports independent PNG images for lock screens and login greeters.
The exporter works without a running compositor, desktop shell or wallpaper
daemon. Noctalia and Umbriel are not required. The locker continues to own locking
and authentication; the display manager continues to own login sessions.

Open **Lock & Login** in the sidebar or from **Automation**. Choose **Lock
screen** or **Login screen** and open setup. **Displays → Lock & Login** also
opens setup directly. Ballpaper remembers your choice of application for each
screen. Select your application and follow its one-time
instructions. Noctalia Greeter offers separate **Edit greeter.toml** and
**Managed through NixOS** instructions; the native file is the default.

The enable button confirms that **you applied the configuration**. It does not
edit or verify another application's configuration. An exported image alone does
not connect a locker or greeter. Legacy enabled targets without a consumer
selection must be configured through this flow before further updates.

![Lock and Login with the Lock screen tab selected and setup required before choosing an image](../website/assets/screenshots/lock-login.webp)

After enabling exports, select **Choose from Library** on the setup page or
in **Lock & Login**. The heading shows which screen you are choosing for.
Search your local Library, filter by favourites or switch between regular
buckets and buckets reserved for that screen. Changes to filters, sort order
and bucket selection here are temporary.

Click an image or press Enter to select it. Confirm a login image before
sharing it with all users. **Cancel** returns to **Lock & Login** without
changing the image. For a file outside the Library, use **Choose file…**.
Enabling exports alone does not create an image.

You can also right-click a Library item → **Lock screen / login background…**
to change either image. Manual login changes ask for confirmation because the
image appears before login for all users. Routine changes need no terminal command.
By default, desktop selections and rotations leave both images unchanged.

To follow desktop wallpaper changes, open **Lock & Login → Lock screen** and
turn on **Auto update Lock Screen wallpaper**. The card shows whether lock
screen exports are enabled. If needed, enable them in **Displays → Lock & Login
→ Lock screen**. The next desktop wallpaper change updates the lock screen.

**On** adds a wallpaper hook to `~/.config/ballpaper/hooks.toml` that runs
`ballpaperctl backgrounds set lockscreen "{path}"`. **Off** removes that hook
and keeps the last image. Other hooks and scheduled **Automatic updates** stay
independent. If both options are on, either can replace the lock screen image.

During rapid changes the hook finishes the current update and keeps only the
newest pending wallpaper across displays. Turning the hook off drops the queued
update. Other event hooks continue to run independently.

Each target has its own **Disable image updates** button. Disabling prevents
future `set` requests, including Library selections and lock-screen portal
updates. It retains the last exported image and external configuration. To stop
displaying that image, select another background in the locker or greeter, or
undo the configuration copied during setup. Locking and login remain enabled.
The explicit CLI `export` command can still prepare a private image while updates
are disabled; it does not publish or refresh a consumer.

## PNG exports

Ballpaper looks up saved edits using a 64-bit FNV-1a hash of the image's
canonical absolute path. The hash identifies a file under
`$XDG_CONFIG_HOME/ballpaper/image-adjustments/` (normally
`~/.config/ballpaper/image-adjustments/`). Ballpaper checks the source path in
that file and reads the saved values. It does not hash the image pixels.

- **Direct copy.** For a private lock screen, Ballpaper can copy an upright,
  static PNG byte for byte, including its metadata. This requires default
  adjustments (hue 0°, saturation, brightness and contrast 100%, no effects).
  Saving a reset restores eligibility even if the settings file still exists.
- **Full export.** Any saved adjustment away from the defaults or any effect
  makes Ballpaper render the full-resolution image and encode a lossless PNG.
  Images needing orientation correction, other formats and all public login
  images also use this path. The encoder preserves transparency and omits
  the alpha channel only when every pixel is opaque.

Before copying, Ballpaper checks the dimensions and checksums and decodes
every row from the same bytes it will publish. A broken pixel stream fails
the export and leaves the previous lock image in place.

Rendered exports use fast PNG compression first. If the file exceeds the
128 MiB limit, Ballpaper retries with adaptive filtering. If the second
attempt is still too large, the export fails before replacing the image.

Save edits before selecting a wallpaper for the lock screen. **Export PNG**
in the editor uses the current draft. Wallpaper portal requests intentionally
ignore saved edits. Videos and animated images use a static poster frame.
Desktop transitions and video playback do not carry over.

The **Current image** preview refreshes when the exported file changes.
The locker or greeter controls placement and fit and may cache the image until
its next launch. Changing an image does not restart a locker, greeter or desktop session.

## Automatic screen updates

1. In **Lock & Login**, choose a screen and **Reserve bucket…**. Create a
   collection or select a named bucket that is free of desktop assignments and
   rules. Add images in **Buckets**, where you can also set **Rotation order**.
   Use **Manage screen rules…** to return.
2. Choose **New rule**. Leave **When** empty for an always-on rotation, or
   add conditions such as weekdays and sunset. Choose a reserved bucket and
   cadence, or choose **One image → Library…** for a single image.
   Selecting an image here fills in the rule draft. Save the rule to use it.
3. Turn **Automatic updates** on for this screen. Login requires explicit
   confirmation because all users can see the image. Check that you are comfortable
   sharing every image, including future additions from folders or online sources.

A reservation applies to the bucket. Files can still appear in other buckets
and in **All wallpapers**. To release a bucket, remove its rule references
and choose **Desktop** in **Buckets**.

**Automation → Rules** checks the first matching rule independently for each
display, the lock screen and the login screen. Put specific rules above an
always-on fallback. A rule prepares one image when it becomes active. If no
rule matches, the last export stays in place. **Use rules** controls all rules.
Turning off a screen's **Automatic updates** pauses just that screen. Disabling
exports or changing its consumer also clears the automatic opt-in.

| Bucket cadence | When Ballpaper prepares another image while the rule is active |
| --- | --- |
| After unlock | On a reported locked-to-unlocked change, ready for the next lock |
| Once per session | On a new sign-in, ready for the next use of the greeter or locker |
| Daily | When the local calendar date changes |
| When rule starts | Only when entering the rule |
| Repeat | After the selected interval, independent of the desktop timer |

The user service must be running. It cannot refresh the greeter while signed
out. Session detection uses the boot and `XDG_SESSION_ID`, falling back to
service start if the session ID is missing. **After unlock** samples the
[logind session lock hint](https://man7.org/linux/man-pages/man5/org.freedesktop.login1.5.html).
Brief locks may be missed. If your locker does not report that hint, choose a
different cadence or call `ballpaperctl backgrounds next lockscreen` from its
post-unlock hook. **Next image** also advances the matching bucket on demand.
Desktop pause, lock, next and transition controls operate separately.

For scripting, reserve a bucket with `ballpaperctl buckets reserve Night lockscreen`.
Use its ID from `ballpaperctl buckets list` in a rule in `schedules.toml`.

```toml
[[rules]]
id = "Next lock"
target = "lockscreen"
bucket = "bucket-1"
cadence = "unlock"
when = { all = [] }
```

The default target is `desktop`. Screen targets are `lockscreen` and `greeter`.
For screen buckets, use `cadence = "daily"`, `"session"` or `"unlock"` (lock only),
or omit cadence and set `interval_seconds` (zero means on entry). Omit `outputs`.
After setup, `ballpaperctl backgrounds automatic lockscreen on` opts in.
Substitute `greeter` to allow public login updates, or use `off` to pause.
Inspect `backgrounds` in `ballpaperctl status` for active rules and export errors.

## Lock screen

The stable image is `$XDG_STATE_HOME/ballpaper/backgrounds/lockscreen.png`, or
`~/.local/state/ballpaper/backgrounds/lockscreen.png` with the default XDG paths.
Ballpaper atomically replaces this file after decoding the new image successfully.
Deleting or moving the original image does not break the lock screen.

```sh
# Print settings using the actual path for this account.
ballpaperctl backgrounds setup swaylock
# Or: hyprlock, noctalia

# Select the consumer and apply its printed settings first:
ballpaperctl backgrounds select lockscreen swaylock
ballpaperctl backgrounds enable lockscreen
ballpaperctl backgrounds set lockscreen /path/to/image.jpg
```

For swaylock, merge the generated `image=` line into the existing config. For
Hyprlock, set `path` in the existing background block, preserving authentication
widgets. For an unlisted locker, choose **Other locker** and use its documented
background-image setting.

### Noctalia lock screen

Select **Noctalia**, then **Copy setup commands**. With Noctalia running, review
and run those commands in your own terminal. They configure:

- `lockscreen.wallpaper` to Ballpaper's exported image path;
- `lockscreen.blurred_desktop = false`, so desktop capture does not replace it;
- Ballpaper's refresh command, so later image changes update Noctalia's cached
  wallpaper using a path based on the exported PNG's contents.

After Noctalia accepts the snapshot and Ballpaper saves `lockscreen.png`,
Ballpaper keeps the active `lockscreen-<hash>.png` and removes older snapshots
from its backgrounds directory. The first successful update also clears snapshots
from earlier versions. Reapplying the same image uses the same path. Point other
programs at `lockscreen.png` if they need a permanent path.

The generated instructions include the actual XDG path for your account. They
are also available with `ballpaperctl backgrounds setup noctalia`. Ballpaper
prints these instructions; it does not silently edit Noctalia's configuration.
Complete them before enabling exports. If you already exported an image, select
it again after setup to apply it to the locker.

A blank lock-screen wallpaper after exporting usually means the consumer has
not been configured to read the exported file. For Noctalia, inspect it with:

```sh
noctalia msg config-get lockscreen.wallpaper
noctalia msg config-get lockscreen.blurred_desktop
```

The wallpaper must be a Ballpaper image path and desktop capture must be `false`.
An empty wallpaper value is not a connection to Ballpaper.

Other persistent lockers can use a refresh command through `ballpaperctl
backgrounds refresh-command EXECUTABLE ARG...`. A whole `{image}` argument becomes
the snapshot path; `{image:toml}` becomes that path quoted as a TOML string.
Arguments are passed directly, without a shell. Plain `export` never runs the
command. A refresh command without either placeholder creates no snapshot.
Failed refresh leaves the stable image unchanged. External side effects cannot
be rolled back, so a failed refresh leaves both the old and attempted snapshots
in place. Plain exports and custom lockers do not trigger snapshot cleanup.

References: [swaylock](https://www.mankier.com/1/swaylock),
[Hyprlock](https://wiki.hypr.land/hypr-ecosystem/user/hyprlock/).

## Login greeter

The greeter needs a public image outside your home directory so it can read it
before login, including when homes are encrypted. Ballpaper shows your exact path:

```text
/var/lib/ballpaper/user-<your numeric UID>/greeter.png
```

Setup has two separate, one-time steps:

1. **Configure your chosen greeter.** Copy the displayed settings into the named
   configuration file, preserving login and authentication settings.
2. **Allow image updates.** Choose **Authorize with polkit…** to request
   administrator approval through your desktop's authentication agent.
   [pkexec](https://polkit.pages.freedesktop.org/polkit/pkexec.1.html) runs the
   system-installed greeter helper with `--setup` to create a dedicated public
   image directory writable by your account. If pkexec or an agent is unavailable,
   choose **Terminal command…**, review the `sudo` command and run it yourself.
   Ballpaper never handles passwords or requests authorization on a timer.

Then confirm the configuration and enable exports. If an image is already
prepared, choose **Apply prepared login image**. Future selections update the
public image directly and atomically, without running another administrator
command. The greeter displays it when it next loads its background; Ballpaper
never restarts a login session.

The setup helper has one fixed parent directory. It rejects unsafe ownership,
permissions, and symlinks before granting access to `user-<UID>` for the invoking
user. It does not grant write access to greeter configuration or install a
passwordless authorization rule. Existing images at the legacy
`/var/lib/ballpaper/greeter.png` are retained; update your consumer to the new,
account-specific path when migrating from the per-image command flow.

| Consumer | Where to apply the displayed settings |
| --- | --- |
| ReGreet | `/etc/greetd/regreet.toml`, or the file passed with `--config` |
| SDDM | The active theme's `theme.conf.user`, if it supports the `background` key |
| Noctalia Greeter | `/var/lib/noctalia-greeter/greeter.toml` |
| Noctalia Greeter managed by NixOS | Explicitly select **Managed through NixOS**, merge the module snippet, and apply it at the next planned reboot |
| Other greeters | The documented image-path setting for that greeter |

Changing the login image affects everyone who uses that configured greeter.
The exported image is publicly readable. This includes images selected by login rules.
The helper's legacy `--publish IMAGE.png` command remains available for explicit
one-off administrator publication, but Ballpaper no longer uses it for routine
changes.

CLI setup follows the same model:

```sh
ballpaperctl backgrounds select greeter regreet
ballpaperctl backgrounds setup regreet
# Apply those settings and confirm them:
ballpaperctl backgrounds enable greeter
ballpaperctl backgrounds set greeter /path/to/image.jpg
# If permissions are missing, review and run the returned one-time --setup command.
# Run set again to publish the prepared image. Later set calls publish directly.
```

References: [ReGreet configuration](https://github.com/rharish101/ReGreet/blob/main/regreet.sample.toml),
[SDDM theme overrides](https://github.com/sddm/sddm/wiki/Theming),
[Noctalia Greeter configuration](https://docs.noctalia.dev/greeter/configuration/).

## Export, status and portal requests

```sh
ballpaperctl backgrounds status
ballpaperctl backgrounds export greeter /path/to/video.mp4
ballpaperctl backgrounds disable lockscreen
```

`export` creates the private PNG without publishing, requiring administrator
access, or requiring the target to be enabled. It reports `published: false`.
Use this to prepare an image or integrate another application. `set greeter`
returns `published: true` when it updates the public image. Before permissions
are set up, it returns `published: false`, `exported_image`, and a shell-quoted
one-time setup `command`; `set lockscreen` replaces the configured locker's image.

Overlapping lock screen `set` and `export` commands share one pending selection.
The newest waiting command can wait up to 30 seconds for the current update.
A superseded command exits successfully with `superseded: true` and
`published: false` and does not run the refresh command.

The Ballpaper XDG portal backend accepts `lockscreen` and `both` once the lock
screen target is enabled. It validates and prepares the lock image before changing
the desktop. Disabled targets, invalid images and cancelled confirmation dialogs
leave both unchanged. A combined request applies the desktop before publishing
the prepared lock image; it is not a cross-process atomic transaction. Runtime
failures return a portal error. Portal images do not inherit saved Ballpaper image
adjustments. Greeter backgrounds are a separate action because the XDG Wallpaper
portal does not define a greeter target.

Desktop rotations never trigger screen exports. No changes to other lockers or greeters are inferred from installed
packages. Actual consumer configuration is necessary before enabling a target.
