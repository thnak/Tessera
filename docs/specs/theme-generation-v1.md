# Theme generation from one seed color v1

Status: normative for the generator behind `tessera theme --seed` and
`tessera::ui::style::generate_theme_asset`. Decision:
[ADR-047](../../decisions/ADR-047-component-library-layers-and-design-language.md) item 5 (the
Instrument design language: neutral greys plus one saturated accent, light/dark/high-contrast, WCAG
2.2 AA for text, the accent never the only carrier of small text), issue
[#79](https://github.com/thnak/Tessera/issues/79). The token set this produces is an ordinary theme
asset: [`stylesheet-v1.md`](stylesheet-v1.md) section 9.1 for its shape,
[`theme-versions-v1.md`](theme-versions-v1.md) for `themeVersions` and pins. This document adds
only how the values are derived and what contrast each role must clear.

Implementation: `include/tessera/ui/style/{color_oklch,contrast,theme_generate}.hpp`,
`src/ui/style/{color_oklch,contrast,theme_generate,theme_generate_tokens,theme_generate_json}.cpp`,
CLI `tools/theme/src/main.cpp`.

## 1. Inputs and outputs

`generate_theme_asset(seed, options, specs)` takes:

| Input | Meaning |
|---|---|
| `seed` | Any color `parse_color` accepts: `#rgb`, `#rrggbb`, `rgb()`, `hsl()`, a named color |
| `options.id_prefix` | Theme ids become `<prefix>-light`, `<prefix>-dark`, `<prefix>-high-contrast`; must match `[a-z][a-z0-9-]*` |
| `options.version` | `MAJOR.MINOR.PATCH` written to `themeVersions`; empty writes an unversioned asset |
| `options.include_accent_scale` | Emit `--accent-50` … `--accent-950` (default true) |
| `specs` | The per-variant derivation table; `instrument_variant_specs()` is the Instrument one |

The output is a `ThemeAsset` with three themes sharing **one token name set in one order**, so a
component that reads a token in one variant finds it in the other two. `format_theme_asset` writes
the JSON (section 6). The same seed and options always produce the same bytes.

`generate_instrument_theme(seed, options)` is the same call with the Instrument table and the
default prefix and version.

## 2. Why OKLCH

sRGB interpolation between two brand colors passes through muddy greys and does not step evenly in
perceived lightness, so a generated ramp built in sRGB looks banded and a dark variant built by
"invert the light one" loses the accent's identity. OKLCH (Ottosson's OKLab in polar form) is
near-perceptually uniform in lightness and keeps hue stable while lightness moves, which is what a
tonal scale and a contrast solve both need.

The conversion lives in `color_oklch.hpp` and is written in the repo rather than pulled in: it is
two 3×3 matrix pairs and a cube root, and ADR-012 forbids a new dependency for that. It is defined
as:

- linear sRGB → OKLab → polar (chroma, hue in degrees), and the exact inverse;
- `max_chroma_in_gamut(lightness, hue)`, a bisection over the chroma axis, so a request that cannot
  be represented is **clamped in chroma** rather than having each channel clipped, which would
  shift the hue;
- 8-bit quantization, applied **before** every contrast measurement, so the checker measures the
  color the app will actually paint.

The unit test pins the conversion against published reference vectors for the sRGB primaries (red
`L 0.627955 C 0.257683 h 29.2339`, green `L 0.866440 C 0.294827 h 142.4953`, blue
`L 0.452014 C 0.313214 h 264.0520`), so a matrix typo cannot pass.

## 3. The derivation

Run in this order. Every color is quantized to 8-bit sRGB before it is measured or written.

1. **Read the seed.** Convert to OKLCH. A seed with chroma below **0.004** has no usable hue, so
   the accent hue falls back to the Instrument hue **254°**; the neutrality of the seed is
   preserved in the neutrals, not by emitting a grey accent.
2. **Accent chroma** is the seed's chroma clamped to **0.060 … 0.170**. The floor keeps a
   low-chroma seed from producing a grey "accent"; the ceiling keeps a very saturated seed from
   clipping against the sRGB boundary at the lighter and darker steps.
3. **Accent tonal scale.** Eleven fixed lightness steps:

   | step | 50 | 100 | 200 | 300 | 400 | 500 | 600 | 700 | 800 | 900 | 950 |
   |---|---|---|---|---|---|---|---|---|---|---|---|
   | L | 0.970 | 0.930 | 0.880 | 0.820 | 0.750 | 0.670 | 0.580 | 0.500 | 0.420 | 0.340 | 0.260 |

   Each step's chroma is the accent chroma scaled by `clamp(1 − 1.9·|L − 0.62|, 0.15, 1)`: full
   around L 0.62, tapering to 15 % at the ends where sRGB has no room, so the pale and dark steps
   do not flatten to grey.
4. **Surfaces** are neutrals at the seed's hue with a small chroma (`neutral_chroma` in the table):
   near-white for light, near-black for dark, white/white/near-white for high contrast.
5. **Solve each role** by walking OKLCH lightness outward from the role's target lightness in
   0.0025 steps, nearest first, and taking the first color that clears its floor (section 4).
   Walking outward rather than only darkening keeps the result as close to the intended look as the
   floor allows in either direction.
6. **The accent role** takes the scale step nearest its target that is a valid fill (its ink clears
   the text floor, and it clears the non-text floor on every surface). If no step qualifies — which
   the sweep never observed — it falls back to the same lightness solve as the other roles.
7. **Status colors** keep conventional hues regardless of the seed — danger 25°, success 148°,
   warning 85° — because a red that is not red is a worse failure than a theme that does not tint
   its errors. They solve to the same fill rule as the accent.
8. **Ink on a fill** is fixed per variant, not chosen by contrast: light and high contrast use
   white, dark uses black. Choosing it by contrast would let a mid-lightness accent flip polarity
   between seeds, so two seeds a few degrees apart could produce inverted buttons.
9. **Assemble and gate.** Quantize, write the tokens, then run `check_theme_contrast` over the
   finished asset. A finding is an error (`TESSERA_THEME_CONTRAST`), never a warning: the
   generator never returns a token set it has not checked.

Every solved pair clears its floor by 1.2 %, so an 8-bit rounding on either side of a comparison
cannot turn a pass into a fail.

## 4. Contrast: which role gets which threshold

WCAG 2.2 AA for normal text is **4.5:1** (SC 1.4.3) and for large text **3:1** (the same
criterion's large-text clause). Non-text components and indicators need **3:1** (SC 1.4.11). The
high-contrast variant is deliberately one step up the WCAG ladder, so it is **7:1 for normal text**
(AAA 1.4.6), **4.5:1 for large text** and **4.5:1 for non-text**. So yes: high contrast needs 7:1,
and this is where it applies.

The checker applies these floors to every theme whose id is `high-contrast` or ends in
`-high-contrast`, so `instrument-high-contrast` and `instrument-dark-high-contrast` both take them.

The role table is `instrument_contrast_pairs()` in `contrast.hpp` — one table, used by the
generator to solve and by the checker to lint, so a role cannot be solved against one floor and
reported against another.

| Role | Pairs | Normal / high contrast |
|---|---|---|
| Normal text | `--on-surface`, `--on-surface-muted` on each of `--surface`, `--surface-raised`, `--surface-sunken`; `--on-accent` on `--accent`; `--on-danger`/`--on-success`/`--on-warning` on their fill; `--window-foreground` on `--window-background` | 4.5:1 / **7:1** |
| Large text | `--accent` on each surface | 3:1 / 4.5:1 |
| Non-text | `--focus-ring`, `--border-strong`, `--danger`, `--success`, `--warning` on each surface | 3:1 / 4.5:1 |

Three deliberate choices:

- **The accent is large text, never small text.** ADR-047 item 5 says the accent is used for fills
  and indicators and never as the only carrier of small text, so the table grants `--accent` the
  3:1 large-text floor and not the 4.5:1 normal-text one. A theme author who wants accent-colored
  body text must not rely on this table to bless it.
- **Text is checked on every surface, not just `--surface`**, because a control on a raised panel
  must be as legible as one on the page.
- **`--border` is intentionally absent.** It is a hairline divider, not a component boundary, and
  SC 1.4.11 does not require 3:1 for it; the shipped Instrument set sits at about 1.6:1 by design.
  `--border-strong` is the boundary role and is checked.

A theme that does not define `--surface` is checked only for the reserved chrome pair
(`stylesheet-v1.md` 9.1/9.2): the built-in `default` theme carries nothing else, and a project
theme may be chrome-only by design.

## 5. Determinism

The same seed and options produce byte-identical output. The only values written are strings (hex
colors, `px`/`ms` lengths, font stacks), so **no floating point is ever formatted** and there is no
rounding mode or locale to drift. The lightness search is a fixed 0.0025 grid with a fixed
tie-break (the darker step), not an open-ended solver; the JSON writer sorts nothing, because token
order is the documented order. Two runs are compared byte-for-byte by the CLI test and by the
golden test.

## 6. Output format

`format_theme_asset` writes `assets.theme` JSON with a two-space indent, one token per line, and a
trailing newline. `schemaVersion`, `start`, `themeVersions` and `themes` appear in that order;
themes follow the spec order; tokens follow the published Instrument order (surfaces and text,
then the accent family, then status, then the reserved chrome pair, then the static design tokens).
The implicit built-in `default` theme is never emitted — it exists only after parsing, and writing
it would replace the built-in chrome pair.

The token names the generator defines, beyond the static design tokens:

| Group | Tokens |
|---|---|
| Surfaces | `--surface`, `--surface-raised`, `--surface-sunken` |
| Text | `--on-surface`, `--on-surface-muted` |
| Lines | `--border` (hairline), `--border-strong` (boundary, 3:1) |
| Accent | `--accent`, `--on-accent`, `--accent-50` … `--accent-950` |
| Status | `--danger`, `--on-danger`, `--success`, `--on-success`, `--warning`, `--on-warning` |
| Focus | `--focus-ring` |
| Derived roles (section 6.1) | `--{accent,danger,success,warning}-{hover,pressed}`, `--surface-{hover,pressed,selected}`, `--{accent,danger,success,warning}-subtle` and `--on-<role>-subtle`, `--data-1` ... `--data-8` |
| Chrome | `--window-background`, `--window-foreground` (follow `--surface`/`--on-surface`) |

### 6.1 Derived roles (issue #618)

Solved after the primary roles from the same table (`src/ui/style/theme/theme_generate_roles.cpp`), so each
clears its floor on its own. They answer the gaps the reference mock found: hover and pressed were an
opacity change, invisible on a primary or danger button and in high contrast; there was no tinted status
background, no selected-row color and no data palette.

| Role | Rule | Floor (normal / high contrast) |
|---|---|---|
| `--<fill>-hover`, `--<fill>-pressed` | The fill moved 0.04 and 0.08 of OKLCH lightness **away from its ink** (a white-ink fill darkens, a black-ink fill lightens), chroma and hue kept. That direction only raises the ink and surface contrast, so a state never trades one floor for another | ink 4.5:1 / 7:1; non-text 3:1 / 4.5:1 on every surface |
| `--surface-hover`, `--surface-pressed` | Neutral, 0.05 and 0.10 of lightness from `--surface` toward the page ink | `--on-surface` 4.5:1 / 7:1 |
| `--surface-selected` | The accent hue at chroma 0.05, 0.10 of lightness from `--surface` | `--on-surface` 4.5:1 / 7:1 |
| `--<role>-subtle` | The role's hue at chroma 0.035, 0.05 of lightness from `--surface`: a tinted background for a banner, badge or chip | `--on-surface` 4.5:1 / 7:1 |
| `--on-<role>-subtle` | The role's hue solved for the text on its subtle background | 4.5:1 / 7:1 |
| `--data-1` ... `--data-8` | Eight categorical hues (blue, orange, green, magenta, cyan, yellow, violet, red) at chroma 0.12 and the status lightness of the variant; the accent scale is the sequential ramp | non-text 3:1 / 4.5:1 on every surface (SC 1.4.11, graphical objects) |

`--on-surface-muted` is **not** promised on the neutral state surfaces. Disabled is not a color role: it is
the `--opacity-disabled` token (0.4, 0.5 in high contrast) over the control's normal colors, and WCAG
exempts inactive components from the contrast floors.
The focus ring is the `--focus-ring` color at `--focus-ring-width` with `--focus-ring-offset` of surface
showing between it and the control, so the 3:1 pair is the ring against the surface, not against a primary
fill (the old 1.00:1 case was a ring drawn flush on an accent fill).

The static tokens grew with the same issue: spacing steps `--space-0-5` (2px), `--space-5` (20px),
`--space-10` (40px) and `--space-12` (48px); `--radius-xl`; `--font-weight-{regular,semibold,bold}`
(400, 600, 700: the Plex Sans faces the font pack ships; `--font-mono` is Plex Mono, shipped since the pack of
#280); `--font-size-{kpi,display}` with line heights; `--motion-easing-{standard,decelerate,accelerate}`;
`--shadow-raised-{y,blur,color}` and `--backdrop-color`; `--focus-ring-{width,offset}`;
`--opacity-disabled`; and size tokens `--size-{icon-sm,icon-md,icon-lg,checkbox,switch-width,switch-height,
switch-thumb,slider-track,slider-thumb,app-bar,sidebar,status-bar}`. The size tokens equal the values the
component CSS uses today (`--size-checkbox` 22 px for the Checkbox and Radio box, `--size-switch-*`
40/24/18 px, slider track 4 px and thumb 16 px, icons 16/20/24 px, app bar 48 px, sidebar 240 px,
status bar 24 px; control sizing #1164), so adopting them is a no-op render.

**Breakpoint tokens do not work in `@media`** (owner, 2026-12-30, #1152). The theme files declare
`--breakpoint-{sm,md,lg}`, but a custom property cannot be read in a media condition, as in a browser,
and this will not be added. A stylesheet writes the length itself (see
[`responsive.md`](../design/responsive.md) section 3). The theme version is
1.1.0 (a minor bump: new tokens, no changed visual).

## 7. CLI

```
tessera theme --seed <color> [--out FILE] [--prefix <id>] [--version <semver>] [--no-accent-scale]
tessera theme --check FILE
```

`--seed` derives and writes (or prints, with no `--out`) a complete token set. `--check` runs the
same checker over an existing token set, generated or hand-edited, and exits 1 with one
`TESSERA_THEME_CONTRAST` line per failing pair; it is the lint the issue asks for, and the test
suite runs it over the shipped `instrument.theme.json`. Exit codes: 0 success, 1 contrast or
unsolvable seed, 2 usage or IO. The binary is `tessera_theme` so a future `tessera` driver can
forward arguments unchanged, the same shape as `tessera icons add`.

## 8. Errors

| Code | Cause |
|---|---|
| `TESSERA_THEME_SEED` | The seed is not a color `parse_color` accepts |
| `TESSERA_THEME_ID_PREFIX` | The id prefix, or a variant suffix, cannot form a valid theme id |
| `TESSERA_THEME_VERSION` | The version is not `MAJOR.MINOR.PATCH` |
| `TESSERA_THEME_UNSOLVABLE` | A role could not reach its floor anywhere in the lightness range |
| `TESSERA_THEME_CONTRAST` | The derived asset still misses a floor; the message names theme, pair, ratio and floor |

## 9. Evidence

- `tests/unit/color_oklch_tests.cpp`: the transfer functions, the published OKLCH reference
  vectors, the 8-bit round trip, gamut clamping through `max_chroma_in_gamut`, hex formatting and
  `parse_oklch`.
- `tests/unit/theme_contrast_tests.cpp`: relative luminance, the 21:1 and 4.5:1 reference ratios,
  the floors per role, the role table's completeness and its accent-as-large-text rule, a broken
  token set that is reported, a missing token that is reported, and the chrome-only exemption.
- `tests/unit/theme_generate_tests.cpp`: a hue-wheel sweep (72 seeds at three lightness levels plus
  the hard accents and the achromatic extremes), identical token sets across the three variants,
  every floor cleared, byte determinism, distinct documents per chromatic seed, the JSON round trip
  through the theme asset parser, and the option surface (`--prefix`, `--version`,
  `--no-accent-scale`) and error codes.
- `tests/unit/theme_golden_tests.cpp` with `tests/golden/theme/{orange,blue}.theme.json`: byte
  goldens for a saturated orange and pure blue.
- `theme_cli` (`tools/theme/run_cli_tests.cmake`): `--seed` writes and is byte-deterministic,
  `--check` accepts its own output and rejects a doctored copy with `TESSERA_THEME_CONTRAST`, an
  invalid seed and an invalid prefix exit non-zero, and the shipped `instrument.theme.json` passes
  the lint.
- `tests/unit/instrument_theme_tests.cpp` and `tests/unit/theme_version_tests.cpp` still cover the
  hand-maintained shipped asset; generated assets use the same checker. The shipped asset's derived roles
  (section 6.1) were solved with the generator's rules from its hand-chosen colors and are linted by
  `tessera theme --check`; `theme_generate` also asserts every state differs from its fill, pressed is
  further than hover, and the data palette keeps every pair at least 0.05 apart in OKLab (the high-contrast variant is the tight one: dark orange, yellow and red sit close at its low lightness, so a chart must not carry meaning by color alone, SC 1.4.1).

### 9.1 The Studio token editor

The Studio Theme panel (#582, `view.theme`, `designer/web/{theme-tokens,theme-contrast}.js`) edits the
tokens of a `*.theme.json` asset or of `:root` custom properties in a stylesheet, one column per variant,
and shows the section 4 contrast table per variant (the high-contrast floors apply to ids containing
`high-contrast`). A write replaces exactly one value span, so comments, order and layout survive, and it is
dispatched as one editor transaction (Ctrl+Z, format and diff apply). A stylesheet edit repaints the Canvas
as a live apply, and so does an edit of the asset `assets.theme` names (#1182): the canvas module applies the
asset text as the `Theme` origin and restyles the running tree in place, with no restart and the state kept
(`tessera_canvas_set_theme`, [`compiler-wasm.md`](../design/compiler-wasm.md) section 10.2). A theme file the config
does not name still takes the restart path. Node gate: `scripts/ci/studio_theme.mjs`; browser gate: `scripts/ci/workbench_theme.mjs`.

For a JSON asset the panel also has a seed action (#1017): a seed colour regenerates the whole file through
`tessera_theme_gen.wasm` (`src/ui/style/theme_generate_entry.*`, the same `generate_instrument_theme` and
`format_theme_asset` as the CLI; `designer/web/theme-seed.js`). The theme-id prefix of the open file is kept, the
write is one editor transaction (Ctrl+Z), and a site without the module shows a sentence. Live reload of an
edited asset in the running preview is #1182 (above). An asset the preview refuses (text that does not parse)
keeps the last good theme; the parser's message shows in the panel's status line and as an error row on the asset
file in Problems until it parses again (#1192).

## 10. Open questions

- The static design tokens (`--space-*`, `--radius-*`, typography, motion) are emitted from a table
  in `theme_generate_tokens.cpp` rather than derived from the seed. Density is the obvious next
  axis (ADR-032 stage 2), and it belongs to a redesign of that table, not to this generator.
- A tactile (material) look is not an Instrument token set: ADR-064 made Instrument the flat demo theme and
  the tactile mock an optional second theme, so gradient pairs, raised and recessed shadow recipes, lip
  highlights and the app-shell part tokens wait for that theme (issue #618 item 1) and for engine support
  for several background layers (#614). A demonstration port now exists as a separate asset,
  `packages/tessera-ui/themes/instrument-material.theme.json` (#1885): the same ids and core token
  values plus the mock's proposed `--mat-*` layer, loaded only by the gallery's `instrument` page. It
  is a measured demo, not Instrument core, and the direction call still belongs to #618.
- The high-contrast variant is light-on-white only. A dark high-contrast variant is a new
  `ThemeVariantSpec`, which the API already accepts; whether the design wants one is a design
  decision, not an implementation one.
