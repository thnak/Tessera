# settings

The Settings starter template (issues #240 and #527, [component-library.md](../../docs/design/component-library.md)
section 8, stage 1): one screen a stranger can read, build and run. `SettingsPage.tsx` is built only from
public library components (`Card`, `Stack`, `Heading`, `Divider`, `Spacer`, `Switch`, `Checkbox`, `RadioGroup`/`Radio`,
`Select` (language and region), `ProgressBar`, `Details`, `TextField`, `Tooltip` (on Save), `Button`) plus the intrinsic `View` and `Text` (a text run stays the intrinsic, #1063); `settings.css` uses theme tokens only, so every theme, density, text
scale and direction restyles it.

It has no `tessera.json` for the reason the gallery has none: it imports library components by relative path
(`./Switch`), and the build copies them next to it. The page is a gallery page, built and goldened by the
gallery harness:

```text
gallery --page settings [--theme instrument-dark] [--density compact] [--text-scale 150] [--rtl]
```

- Goldens: `tests/golden/gallery/settings_*.png` (three themes, compact, text scale 150, right to left), ctest
  `gallery_golden_settings_*`, lavapipe only.
- Interaction and codegen compile test: ctest `gallery_settings_runtime` builds the generated page through the
  codegen CLI and the C++ compiler, then drives it in the window fixture with the real `InputRouter`
  (pointer, Space, Enter, arrows, Escape; the Select's list and the Tooltip on the overlay host).
- Web: the same page is `?page=settings` in the `gallery_web` target.

## Gaps the template exposed

Heading, Divider, Spacer, Card and Stack replaced the plain `View` classes the first version used (#1063), and
`Text` stays the intrinsic by decision; the stage-1 specs are under `docs/specs/components/`. The `ProgressBar`
track fills the card (`width: 100%` down the wrapper chain, #1167), guarded by `library_controls_style`. Still open:
Badge and a navigation shell, each an issue. The display name is the library `TextField` (it
restates `Field`'s label/helper/error because `Field` needs a surrounding `Form`, #1064).

`Spacer` and `Stack` rely on the component-host default (ADR-136): a host is `display: contents`, so a grow or a
cross-axis stretch on the root reaches the flex parent. The two type selectors in `layout.css` restate that default;
they are kept so the sheet reads standalone.
