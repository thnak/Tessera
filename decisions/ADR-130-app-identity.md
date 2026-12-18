# ADR-130: App identity: display name, icon, id, publisher, description and categories in `app`, platform files generated from them

- Status: Implemented
- Date: 2026-12-10
- Area: tooling
- Issues: none
- Evidence: [app identity spec](../docs/specs/app-identity-v1.md) and the `tessera_identity` tooling generate the Windows/Linux/web/macOS/Android files from `app` fields; [project-config-v1.md](../docs/specs/project-config-v1.md) adds the schema.
- Related: [ADR-014](ADR-014-project-config-format.md) (project config format), [ADR-031](ADR-031-production-tooling-and-distribution.md) (production tooling and distribution), [ADR-044](ADR-044-system-window-chrome-in-v1.md) (window chrome; the window title), [ADR-057](ADR-057-vector-paths-thorvg-default-and-exit.md) (the SVG path seam used to render the icon), [ADR-009](ADR-009-deterministic-headless-golden-tests.md) (deterministic output), [ADR-012](ADR-012-static-linking.md) (no new dependency), [spec](../docs/specs/app-identity-v1.md), [guide](../docs/guides/app-identity.md)
- Terms: the **app id** is the reverse-DNS name that identifies an app to an OS, a store or a browser; the **master** is the one SVG every icon size is rendered from; **golden** and **V1** are in the [glossary](../docs/reference/glossary.md).

## Context

An app had `app.name` (a lowercase token for file names and C++), a version and a namespace. There was
no place to say what the app is called to a person, what it looks like, or what an operating system
should register it as. The consequences were concrete: the window title came from a literal in
`main.cpp`, a Windows executable had the generic icon and an empty version resource, an Android
manifest, a `.desktop` file and a web manifest each had to be written by hand from nothing, and a
store submission needs an application id the project had no field for.

The owner found the gap and asked for the fields, their validation, the generated platform files and a
default icon, because the project has no icon of its own yet.

## Decision

1. **Six optional fields in `app`**: `displayName` (free text), `icon` (one SVG master, optional PNG
   override per size), `id` (reverse-DNS), `publisher`, `description`, `categories` (a closed set, the
   freedesktop.org main categories). `window.title` defaults to `displayName`. Defaults make every
   field optional, so no existing project changes meaning except that an unset `window.title` now
   follows the title-cased display name.
2. **One strict id spelling** valid on every platform: `[a-z][a-z0-9_]*` segments, two or more, no Java
   keyword, 155 characters at most. It is stricter than the web or D-Bus need, so no platform ever
   translates it. The default `com.example.<namespace>` is valid and warns.
3. **Named diagnostics** (`TESSERA_APP_*`, spec section 7) for every refusal, naming the field and the
   fix. Unknown `app` members are errors, as the project config already requires.
4. **A generator, `tessera_identity`**, turns the identity into the Windows resource script, manifest
   and ICO, the Linux desktop entry and hicolor icons, the web manifest and favicons, the Android
   manifest, string resource and mipmaps, the macOS `Info.plist` and ICNS, and a C++ header of the names.
   Output is deterministic and goldened. It is a separate executable plus a library, so a build, a CI
   step and the scaffolder all run the same code.
5. **The SVG master is rendered by the engine's own path seam** (ADR-057), not by a new dependency, so
   the pixels are a function of the SVG alone and ADR-012 and the dependency tables are untouched. The
   PNG, ICO and ICNS containers are assembled by about 100 lines of code, because each is a small,
   documented layout and no library is warranted.
6. **`tessera new` ships a default display name and a default icon**: the title-cased project name and
   an original geometric mark (a mosaic of tiles, one turned) written to `assets/icon.svg` and named by
   `app.icon`, under 2 KB, readable at 16 and at 256 pixels and on a light or a dark page. The scaffold
   also writes a placeholder id and the `Utility` category, and its CMake runs the generator.
7. **`schemaVersion` stays 2.** The fields are additive. The one semantic edge is `window.title`: its
   documented default stays "app name" and the name shown for an absent title is now `displayName`
   (see the Open decision below).

## Consequences

- A project gets a correct name, icon and version resource on Windows and a desktop entry on Linux
  from five lines of `tessera.json`, and the Android, macOS and web files from one command.
- The default mark is a placeholder the owner replaces by editing one path; nothing else changes.
- A build without ThorVG cannot render icons; it writes the text files and warns
  (`TESSERA_APP_ICON_NO_RASTER`) instead of failing, so the Windows lane (ThorVG off) still builds.
- The Android and macOS outputs are goldened as text only. They have not run on a device or a Mac, and
  the spec says so.
- Not decided here and left open: the Wayland `app_id` of the window (it is still the fixed
  `dev.tessera.app`, so a shell cannot yet match the window to the desktop entry), AppStream metainfo,
  an Android adaptive icon, MSIX and Store manifests, and per-locale display names.

## Open decision for the owner

`window.title` is documented as defaulting to "app name", and no engine code ever read that default
(the generator wrote the title into a C++ literal). Letting an absent title follow `displayName` is
the behaviour asked for, but the version-policy gate treats a changed default as a breaking schema
change. This ADR keeps the table cell as it was and states the new resolution in the identity spec, so
the gate stays green and no `schemaVersion` bump touches every project file. If the owner prefers the
strict reading, the alternative is `schemaVersion` 3 with a one-line migration (change the number), as
for 1 to 2 on 2026-12-07; every fixture and sample that names `"schemaVersion": 2` would change.

## Alternatives considered

- **Hand-written platform files per project** (status quo): they drift and nobody validates them.
- **A third-party icon or manifest library** (an ICO writer, an SVG rasterizer): the repository already
  has an SVG rasterizer behind a seam, and the containers are tiny; a dependency would need a licence
  and notice entry for no gain.
- **A looser id** (allow hyphens, capitals): valid on some platforms and not Android, which would force
  a per-platform translation and two spellings of one app.
- **Requiring the fields**: breaks every existing project for no benefit; defaults plus a warning on the
  placeholder id cover it.
- **Bumping `schemaVersion`**: the versioning rules reserve a bump for a changed meaning or a removal.
  Only the `window.title` resolution could count (see the Open decision), and a bump would touch every
  project file for a display string.
