# App identity guide: name, icon, id

Status: how-to for [`app-identity-v1.md`](../specs/app-identity-v1.md) ([ADR-128](../../decisions/ADR-128-app-identity.md)).
Terms (**app id**, **master**, **override**, **hicolor**) are defined in the spec.

## 1. The fields

```json
{
  "app": {
    "name": "hello-world",
    "displayName": "Hello World",
    "version": "0.1.0",
    "id": "com.example.hello_world",
    "publisher": "Example Studio",
    "description": "A small greeting app.",
    "categories": ["Utility"],
    "icon": "assets/icon.svg",
    "entry": "ui/App.tsx",
    "namespace": "hello_world",
    "targets": ["windows", "linux"],
    "renderer": "vulkan"
  }
}
```

- `displayName` is what people see (window title bar, task switcher, store listing). It may have
  spaces and accents. Leave it out and it is the project name in title case. `window.title` follows it
  unless you set `window.title` yourself.
- `id` is the name an OS or a store knows the app by. Pick a domain you own, reversed, with
  lowercase letters, digits and `_` only: `com.acme.hello_world`. Changing it later makes the OS see a
  different app (a new Android listing, new Windows taskbar pins), so settle it before you ship.
  The scaffold writes `com.example.<name>`, which is valid and builds but is a placeholder.
- `publisher`, `description` and `categories` are optional. Categories are the desktop-entry main
  categories (`Utility`, `Game`, `Graphics`, `Office`, ...; the spec lists them).

## 2. Check and generate

```bash
tessera_identity check --project .                       # validate only
tessera_identity emit  --project . --out build/identity  # every platform
tessera_identity emit  --project . --out build/identity --platform linux --platform web
tessera_identity emit  --project . --out build/identity --check   # fail on a stale file
```

A project made by `tessera new` runs this for you: the CMake file generates `app_identity.g.hpp` (the
window title), on Windows the resource script that gives the executable its icon, version resource
and manifest, and on Linux the desktop entry and icons (`cmake --install` puts them under
`share/applications` and `share/icons/hicolor`). Errors name the field:

```text
error TESSERA_APP_ID_INVALID: app.id: `fixture` is not a valid application id: must be reverse-DNS with at least two segments, such as com.example.app
error TESSERA_APP_ICON_ASPECT: app.icon: `assets/icon.svg` is 64 x 48, not square: an app icon must have a 1:1 aspect ratio (use a square viewBox)
```

## 3. Replace the default icon

`tessera new` writes `assets/icon.svg`, a placeholder. To use your own:

1. Draw a square SVG (a square `viewBox`, for example `0 0 64 64`). Keep to solid shapes: paths,
   rectangles, circles, solid fills and strokes. Text, images, gradients, filters, clips, masks and
   animation are refused (`TESSERA_APP_ICON_DECODE`); convert text to outlines first.
2. Save it in the project, for example `assets/icon.svg`, and point `app.icon` at it. Delete the
   placeholder or overwrite it.
3. Rebuild. Every size (16 to 1024 pixels) is rendered from the one file.
4. Look at the 16 and 32 pixel renders (`build/identity/linux/icons/hicolor/16x16/apps/<id>.png`). A
   mark that is a good logo at 256 pixels is often mush at 16. If so, either simplify the SVG (fewer,
   larger shapes) or hand-draw the small sizes and list them:

```json
"icon": { "svg": "assets/icon.svg", "raster": { "16": "assets/icon-16.png", "32": "assets/icon-32.png" } }
```

An override must be exactly its size in pixels and is used as written. Give the mark its own
background or border if it has to work on both a light and a dark page: a thin dark mark disappears on
a dark taskbar. There is no separate dark variant in this version.

## 4. The default mark

The mark `tessera new` writes is original artwork, 717 bytes: a rounded navy square holding a mosaic of
four tiles (blue, amber and green squares and a coral square turned 45 degrees). It is a nod to the
project name (a tessera is a mosaic tile) and nothing else; it copies no logo. Design notes the tests
check: four distinct colours survive at 16 pixels, the base carries a lighter border so the mark has
3:1 contrast against both a white and a near-black page, and the file is under 2 KB. The 32 pixel
render is a pixel-exact golden (`tests/golden/identity/default-icon-32.png`). Replace it freely; it is
a placeholder and an owner decision, not a brand.

## 5. Platforms that are not built for you

The scaffold's CMake covers the host platform. For the others run `emit` with the platform and
copy the result in:

| Platform | Command | Where the files go |
|---|---|---|
| Android | `--platform android` | `AndroidManifest.xml` and `res/` into the Gradle app module; read `identity.properties` for `applicationId`, `versionName`, `versionCode` in `build.gradle.kts`. Do not change the Gradle `namespace`. |
| macOS | `--platform macos` | `Info.plist` to `<App>.app/Contents/`, `AppIcon.icns` to `Contents/Resources/` |
| Web | `--platform web` | next to the page; paste `head.html` into the `<head>` |

The Android and macOS files are generated and tested as text. They have not been run on a device or a
Mac. Treat the first real install as the test.

## 6. Limits to know

- No raster backend (`TESSERA_ENABLE_THORVG=OFF`, the Windows CI lane): the text files are written and
  the icon files are not, with `TESSERA_APP_ICON_NO_RASTER`. Supply overrides for every size of a
  platform to avoid the warning.
- A Wayland shell matches a window to a desktop entry by `app_id`, which the engine still sets to a
  fixed value. The icon in the launcher is right; the icon of the running window may be generic until
  that is wired.
- One display name for all locales; localized names belong with [i18n](../specs/i18n-v1.md).
