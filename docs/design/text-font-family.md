# CSS `font-family` selection

Status: implemented. Text stack: [text.md](text.md); decision: [ADR-006](../../decisions/ADR-006-text-stack.md) item 4.

## 1. Which faces exist

An app registers faces where it already does: `WindowOptions::font_path` and `extra_font_paths`
(or `font_data`), the same fields of `CaptureOptions` and `DeviceOptions`, and the web driver's
`font_paths`. Each file carries its own family name (the typographic family, so `Phudu ExtraBold`
is family `Phudu`) and weight. There is no separate registration table and no `@font-face`. `app::add_font_packs`
(`tessera/app/font_packs.hpp`) fills those fields from the `font-pack.json` manifests of font packs,
so an app does not list the files. A theme pin or `tessera.json` `assets.fontPack` does not load faces
by itself ([theme-versions-v1.md](../specs/theme-versions-v1.md) section 5).

The family of the **first** face is the default family.

## 2. How a face is chosen

`WeightedShaper` picks, per run:

1. The family: the first name of the element's computed `font-family` that a loaded face has,
   compared ASCII case-insensitively with quotes removed. `monospace` also matches the first
   fixed-pitch family. Other generic names (`serif`, `sans-serif`, `system-ui`) match only a face of
   that name. No match, or no `font-family`, is the default family.
2. The face: CSS Fonts 4 weight matching inside that family (no synthetic bold, no italic faces, no
   `font-stretch`). Another family's weight never serves a request.
3. Fallback: when the chosen face lacks a glyph, clusters take the first face of the list that
   covers them, then the default family ([text.md](text.md) section 4, `FallbackShaper`). A list-less
   element does not fall back.

Line metrics come from the face of step 2.

## 3. Measure, paint and caches

The list is interned once per distinct style into a one-byte `TextStyle::font_family`
(`text/font_family.hpp`, at most 255 distinct lists and 16 names each; past that a list means the
default family and is counted). Layout measuring, paint wrapping and drawing all read that field and
ask the same shaper, so they agree. It is part of every text measure, layout, advance and shaped-run
cache key, of the recorded paint op and of the layout digest. `Glyph::face` is the index into the
loaded faces and the glyph atlas keys on it, so two families never share a glyph. No step allocates
per frame: the family of a list is memoized per shaper.

## 4. Limits

- An inline `<span>` keeps the paragraph's family, like its other metric fields
  ([elements-basic.md](../specs/jsx-intrinsics-v1/elements-basic.md) section 2.1), so `<code>`
  inside a sentence does not switch to a monospace face; a block `<pre>` does.
- Chart labels (`FontChartTextBackend`) use the one face the host gave the backend.
- The browser preview (`tessera_canvas_set_font`, `tessera_canvas_add_font`) paints with the faces
  the page hands it; the Studio page hands it one.
