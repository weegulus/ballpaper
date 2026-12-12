# Custom effects

Open **Effects → Import effect…**, paste the path to a JSON effect package or
`.glsl` file, then choose **Import & preview**. Ballpaper compiles the shader
before adding it. A failed import displays the compiler's message and leaves
My effects unchanged.

Importing does not change your desktop default. Preview the result, adjust its
duration and direction, then **Save** to use it for future wallpaper changes.
The app preview and desktop use the same effect renderer. Imported effects are
tagged **Automatic swap** and are used for wallpaper rotation. Picker departure
and expansion have their own motion effects.

## A working package

Try [Soft diamond](../data/effects/soft-diamond.json), or create a file containing:

```json
{
  "format": "ballpaper-effect",
  "version": 1,
  "name": "My fade",
  "description": "A gentle blend between wallpapers.",
  "duration_ms": 1200,
  "shader": "vec4 transition(vec2 p) { return mix(getFromColor(p), getToColor(p), progress); }"
}
```

A raw `.glsl` file contains only the shader source. Its filename becomes the
library name, and its initial duration is one second. Both formats use the same
shader interface.

## Shader interface

Write an OpenGL ES 2 fragment-shader function:

```glsl
vec4 transition(vec2 p) {
    return mix(getFromColor(p), getToColor(p), progress);
}
```

Ballpaper supplies these values; do not redeclare them:

| Name | Meaning |
| --- | --- |
| `p` | Image coordinate passed to your function; `(0, 0)` is the upper-left corner |
| `progress` | Transition progress from `0.0` to `1.0` |
| `getFromColor(vec2)` | Sample the outgoing wallpaper with its configured fit |
| `getToColor(vec2)` | Sample the incoming wallpaper with its configured fit |
| `ratio` | Preview or display width divided by height |
| `direction` | Left `(-1, 0)`, right `(1, 0)`, up `(0, -1)` or down `(0, 1)` |

Return a `vec4` colour. Ballpaper supplies the shader entry point, textures,
precision declaration and final opacity. It renders exact outgoing/incoming
images at the two endpoints. Do not include `main()`, `#version`, or repeat the
supplied declarations. Additional configurable uniforms and texture files are
not part of this import format; use constants for effect-specific parameters.
This is a small, GL Transitions-style interface, not a general shader-pack loader.

Packages support names up to 80 characters, descriptions up to 500 characters,
shader source up to 64 KiB, and durations from 100 to 5000 ms. The input file must
be smaller than 128 KiB. The library supports 64 imported effects.

## Organise and restore

**My effects** searches names, descriptions and role tags; **Ctrl+F** focuses its search.
Hover over a card to play its preview and click it to open the editor. Preview
cards use two bundled sample images. The editor uses your own library when it
contains images, with the samples as a fallback.

**Hide** takes a card out of My effects. **Add effects** restores removed
bundled or imported cards. Removal does not change an existing desktop default
or per-picker setting. Imported shader source is retained so those references
keep working. Original import files are never edited or deleted.

The library is stored in `$XDG_CONFIG_HOME/ballpaper/effects.toml` (normally
`~/.config/ballpaper/effects.toml`). It contains the copied shader source and
library membership. Importing the same name and source again restores the
existing card without creating a duplicate. Changing the shader and importing
it creates a separate effect, preserving the version already in use.
