# App identity v1: display name, icon, id, publisher, description, categories

Status: implemented for Windows, Linux and the C++ names header; the Android, macOS and web files are
generated and tested as text but have not run on a device, a Mac or in a browser (section 8).
Decision: [ADR-130](../../decisions/ADR-130-app-identity.md). The fields live in the `app` table of
[`project-config-v1.md`](project-config-v1.md); how to use and replace them:
[`app-identity.md`](../guides/app-identity.md). Terms: **app id** is the reverse-DNS name that
identifies the app to an operating system, a store or a browser (Android `applicationId`, macOS
`CFBundleIdentifier`, the `.desktop` file name, the web manifest `id`); **master** is the one SVG
file every icon size is rendered from; **override** is a PNG the project supplies for one size
instead; **hicolor** is the freedesktop.org fallback icon theme; **ICO** and **ICNS** are the Windows
and macOS icon container formats; **golden** is defined in the [glossary](../reference/glossary.md).

## 1. Why

Before this spec a Tessera app had a short `app.name` (a lowercase file-name token) and nothing a
person or an operating system could show: no name with spaces or accents, no icon, no id a store
accepts, no publisher, description or category. The platform files that carry those (a Windows
resource script, an Android manifest, a `.desktop` file, a property list, a web manifest) were
written by hand per platform and drifted. This spec adds six optional fields, validates them once,
and generates every platform file from them, deterministically.

## 2. Fields

All six are members of `app`. All are optional: a project written before this spec stays valid and
gets the defaults of section 4. The current project `schemaVersion` is `3` (section 9; the
app-identity fields themselves were additive in version 2).

| Field | Type | Default | Rules |
|---|---|---|---|
| `displayName` | string | `app.name` in title case | The name people see. Free text: spaces, accents and symbols are allowed. 1 to 64 characters (Unicode code points), no control character or line break, no leading or trailing space |
| `icon` | string or object | the framework default mark | A project-relative path to an SVG master, or `{ "svg": path, "raster": { "<size>": path } }` (section 5) |
| `id` | string | `com.example.<app.namespace>` (warning) | Reverse-DNS, section 3 |
| `publisher` | string | empty (omitted from every output) | Free text, 1 to 100 characters, same character rules as `displayName` |
| `description` | string | empty (omitted; the Windows file description falls back to `displayName`) | Free text, 1 to 200 characters, one line |
| `categories` | string[] | `["Utility"]` | 1 to 3 distinct names from the closed set of section 6.6 |

`window.title` (project-config-v1.md, `window`) is documented there as defaulting to "app name"; with
this spec the app name that is shown is `displayName`, so an absent `window.title` is the display name.
An explicit `window.title` wins and follows the same character rules (1 to 128 characters).

Unknown members of `app` are errors (`TESSERA_APP_UNKNOWN_FIELD`), as for every table of the project
config. The members are the six above and `name`, `version`, `entry`, `namespace`, `targets`,
`renderer`.

## 3. The application id

`app.id` must satisfy all of:

- two or more segments separated by `.`, at most 155 characters in total;
- each segment matches `[a-z][a-z0-9_]*`: lowercase, starts with a letter, no hyphen, no empty segment;
- no segment is a Java keyword (Android turns the id into a Java package; `com.example.class` is
  refused).

This is stricter than any one platform (D-Bus and the web allow hyphens and capitals) on purpose: one
spelling is valid on Windows, Linux, Android, macOS and the web, so the id never needs translating.
The default `com.example.<namespace>` is a placeholder in a domain nobody owns; it is valid, builds,
and warns (`TESSERA_APP_ID_DEFAULTED`) so it is replaced before a store sees it.

## 4. Defaults

| Absent field | Result |
|---|---|
| `displayName` | `app.name` with each `-` a space and each word capitalised (`hello-world` becomes `Hello World`) |
| `id` | `com.example.` plus `app.namespace`, with a warning |
| `icon` | the framework default mark, an original geometric mosaic-tile mark (see the guide) |
| `categories` | `["Utility"]` |
| `publisher`, `description` | empty |
| `window.title` | `displayName` |

## 5. Icons

The **master** is one SVG file. It must be square (width and height, or `viewBox`, within 0.5 percent
of 1:1), and it must stay inside the static-icon subset of the vector path seam
([ADR-057](../../decisions/ADR-057-vector-paths-thorvg-default-and-exit.md)): paths, rectangles,
circles and the like with solid fills and strokes; no text, image, gradient, filter, clip, mask or
animation. A master that uses unsupported content fails with `TESSERA_APP_ICON_DECODE` naming the
cause.

Every size an output needs is rendered from the master by the engine's own SVG loader and CPU
rasterizer (the same code that draws icons in the UI): single-threaded, no clock, no system font, no
random value, so the PNG bytes are a pure function of the SVG and the size. The sizes are 16, 24, 32,
48, 64, 72, 96, 128, 144, 180, 192, 256, 512 and 1024 pixels.

A project may supply an **override** PNG for any of those sizes (hand-tuned small sizes are the usual
reason). An override must be exactly `size` x `size` pixels; it is copied byte for byte, and the
other sizes are still rendered. Overrides require the master. Paths are project-relative with `/`
separators and must not contain `.`, `..` or an empty segment; the master ends in `.svg`, an override
in `.png`.

A build with no SVG rasterizer (`TESSERA_ENABLE_THORVG=OFF`) cannot render. It still writes every text
file, leaves out the icon files and every reference to them, and reports one warning per platform
(`TESSERA_APP_ICON_NO_RASTER`). Listing an override for every size of a platform avoids the warning.

## 6. Generated files

`tessera_identity emit --project DIR --out DIR [--platform NAME]...` writes one subdirectory per
platform (default all). Every file is a pure function of the identity and the icon: LF line endings,
UTF-8, no timestamp, no host path. Strings are escaped for the format they land in (XML, a Windows
resource string, JSON, a C++ string literal, a `.desktop` value).

### 6.1 Windows (`windows/`)

- `app.rc`: the icon (resource 1), the application manifest (resource 1, type 24) and a
  `VERSIONINFO` with `CompanyName` (publisher, when set), `FileDescription`, `FileVersion`,
  `InternalName`, `OriginalFilename`, `ProductName`, `ProductVersion`. Each of MAJOR, MINOR and PATCH
  must be at most 65535 (a Windows version component is 16 bits).
- `app.manifest`: `assemblyIdentity` named by the app id, the Windows 10 compatibility entry and
  per-monitor v2 DPI awareness (what the engine already requests at run time, now from the first
  instruction).
- `app.ico`: PNG-compressed entries for 16, 24, 32, 48, 64, 128 and 256 pixels.

An executable that embeds `app.rc` must link with `/MANIFEST:NO`; otherwise the linker's own manifest
is a duplicate resource. The `tessera new` CMake does both.

### 6.2 Linux (`linux/`)

`<id>.desktop` (Name, Comment, Exec, Icon, Categories), `icons/hicolor/<S>x<S>/apps/<id>.png` for 16,
24, 32, 48, 64, 128, 256 and 512, and `icons/hicolor/scalable/apps/<id>.svg` (the master). The Icon
key names the id, so the entry resolves through the icon theme from a package or a per-user install.

### 6.3 Android (`android/`)

`AndroidManifest.xml` (`android:label`, `android:icon`, `android:appCategory` when the first category
maps), `res/values/strings.xml` (`app_name`), `res/mipmap-{mdpi,hdpi,xhdpi,xxhdpi,xxxhdpi}/ic_launcher.png`
(48, 72, 96, 144, 192), `play-store-icon.png` (512) and `identity.properties` (`applicationId`,
`versionName`, `versionCode` = MAJOR*1000000 + MINOR*1000 + PATCH; MAJOR at most 2000, MINOR and PATCH
at most 999). The Gradle `namespace` is not changed: the shell activity `.TesseraActivity` is resolved
against it. The launcher icon is a plain bitmap; an adaptive icon needs a separate foreground design.

### 6.4 Web (`web/`)

`manifest.webmanifest` (name, short_name = the first 12 characters, id, description, start_url,
scope, display, categories mapped to web tokens, icons), `head.html` (title, application-name,
description, manifest, icon and apple-touch-icon links), `favicon.svg` (the master), `favicon.ico`
(16, 32, 48), `icon-192.png`, `icon-512.png` and `apple-touch-icon.png` (180).

### 6.5 macOS (`macos/`)

`Info.plist` (CFBundleName, CFBundleDisplayName, CFBundleIdentifier, CFBundleExecutable,
CFBundleShortVersionString, CFBundleVersion, CFBundleIconFile, LSApplicationCategoryType,
NSHumanReadableCopyright from the publisher) and `AppIcon.icns` (PNG chunks `icp4`, `icp5`, `icp6`,
`ic07` to `ic14`, sizes 16 to 1024). The version strings use MAJOR.MINOR.PATCH.

### 6.6 C++ (`cpp/app_identity.g.hpp`) and categories

`namespace <app.namespace>::identity` with `inline constexpr std::string_view` constants
`kDisplayName`, `kWindowTitle`, `kId`, `kPublisher`, `kDescription`, `kVersion`. The scaffolded
`main.cpp` reads its window title from it.

Categories are the freedesktop.org main categories, written as in a desktop entry: `AudioVideo`,
`Audio`, `Video`, `Development`, `Education`, `Game`, `Graphics`, `Network`, `Office`, `Science`,
`Settings`, `System`, `Utility`. They map to the web manifest `categories` token of each (for example
`Game` to `games`), and the first one maps to `android:appCategory` (`Game` to `game`, `Office` to
`productivity`; none for `Education`, `Network`, `Science`, `Settings`, `System`, `Utility`) and to
`LSApplicationCategoryType` (`Game` to `public.app-category.games`).

## 7. Diagnostics

Stable codes, reported as `error|warning <code>: <field>: <message>` by `tessera_identity` (exit
code 1 on any error, nothing written). A message names the field and what to change, never an absolute
path.

| Code | Severity | Meaning |
|---|---|---|
| `TESSERA_APP_UNKNOWN_FIELD` | error | Unknown member of `app` or of `app.icon` |
| `TESSERA_APP_MISSING`, `TESSERA_APP_FIELD_MISSING` | error | No `app` table; `name` or `namespace` absent |
| `TESSERA_APP_VERSION_INVALID` | error | `app.version` is not SemVer, or a component is out of range for a platform |
| `TESSERA_APP_DISPLAY_NAME_INVALID`, `TESSERA_APP_PUBLISHER_INVALID`, `TESSERA_APP_DESCRIPTION_INVALID`, `TESSERA_APP_WINDOW_TITLE_INVALID` | error | Wrong type, empty, too long, control character, surrounding space |
| `TESSERA_APP_ID_INVALID` | error | Not a valid application id (section 3); the message says which rule |
| `TESSERA_APP_ID_DEFAULTED` | warning | `app.id` absent: the placeholder is used |
| `TESSERA_APP_CATEGORY_UNKNOWN`, `TESSERA_APP_CATEGORY_DUPLICATE` | error | Not in the set, wrong count, or listed twice |
| `TESSERA_APP_ICON_PATH` | error | Not a project-relative path, wrong extension, or overrides without the master |
| `TESSERA_APP_ICON_SIZE_KEY` | error | An override key that is not one of the sizes of section 5 |
| `TESSERA_APP_ICON_MISSING` | error | The master or an override file does not exist |
| `TESSERA_APP_ICON_ASPECT` | error | The master, or an override, is not square |
| `TESSERA_APP_ICON_RASTER_SIZE` | error | An override's pixel size differs from its key |
| `TESSERA_APP_ICON_DECODE` | error | Not an SVG or PNG, or the SVG uses content the static-icon subset does not render |
| `TESSERA_APP_ICON_NO_RASTER` | warning | This build cannot render the icon files (section 5) |
| `TESSERA_APP_CONFIG_MISSING`, `TESSERA_APP_CONFIG_INVALID` | error | No `tessera.json`, or it is not JSON |
| `TESSERA_APP_IDENTITY_STALE`, `TESSERA_APP_IDENTITY_WRITE` | error | `emit --check` found a missing or different file; a file could not be written |

## 8. Build integration and what is not wired

- **Wired.** `tessera new` writes the fields and `assets/icon.svg`; its CMake runs `tessera_identity`
  for the C++ header and the host platform (Windows: resource script embedded into the executable;
  Linux: desktop entry and icons, with install rules).
- **Run by hand.** `--platform android`, `macos` and `web`: copy the files into the Gradle project, the
  app bundle or the page. The Android and macOS output is covered by text goldens only; no device or
  Mac ran it. The web files were not served to a browser.
- **Not done.** The Linux window still reports the fixed Wayland `app_id` `dev.tessera.app`, so a
  Wayland shell does not yet match the window to the `.desktop` file; the id has to reach the window
  options first. No AppStream metainfo, no Android adaptive icon, no MSIX or Store manifest, no
  localized display names ([i18n-v1](i18n-v1.md) owns locales).

## 9. Versioning

Adding optional `app` fields is additive: `schemaVersion` stays `3` (it was bumped from `2` to
`3` for the `ui.hooks` change of [project-config-v1.md](project-config-v1.md), Versioning). The version-policy gate does not see a
change in the `window.title` row, which still says "app name": the value an absent `window.title`
resolves to is now the display name (the title-cased app name unless set), where the generator
before this spec put the app name in a C++ literal. A project that wants the old lowercase text sets
`window.title` itself. Whether that reading is acceptable, or the default change should instead
be recorded explicitly in the schema versioning table, is an owner decision in
[ADR-130](../../decisions/ADR-130-app-identity.md). The diagnostic codes above are stable; new ones
are added, none changes meaning.

## 10. Tests

`identity_core` (rules, reader, icon-file checks, ICO and ICNS layout, goldens of every text file in
`tests/golden/identity/emit`), `identity_driver` (pixels of the default mark at 16, 32 and 256 pixels,
contrast on a light and a dark page, the whole project-to-files path, `--check`, refusal to write on
error), `identity_cli_*` (exit code and diagnostic) and `new_project` (the scaffold). The pixel
golden `default-icon-32.png` is compared exactly. Refresh goldens with `--update-goldens` and review the
diff.
