# Using Tailwind and Sass output

Tessera does not run Tailwind, Sass or PostCSS. The project's own build writes `.css` files, and
Tessera reads them as ordinary stylesheets
([ADR-058](../../decisions/ADR-058-react-vite-port-compatibility-tiers.md) section 1, class C). This guide
states what that output does in Tessera and how to set up the build. The rules of the CSS subset
itself are in [stylesheet-v1](../specs/stylesheet-v1.md).

## What was measured

Tailwind CSS 4.3.5 (`@tailwindcss/cli`, plain and `--minify`), Tailwind CSS 3.4.19 and Dart Sass
(the `sass` npm package), on a dashboard with a settings form (50 elements) and an SCSS page with
nesting, mixins, variables and loops (34 elements). Linux, the design-time preview, IBM Plex Sans.
Layout boxes and computed values were compared with Chromium at 1280 and 400 px wide, and paint
cases with lavapipe pixels.

Not measured: a generated native app, Windows, Wasm, Tailwind plugins, animations and transitions in
motion, `filter`, `backdrop-filter`, `mix-blend-mode` and `::placeholder` colour.

## Setup

Run the CSS build first and import its output:

```tsx
import "./app.css";
```

For Tailwind 4, add this to the input file:

```css
@import "tailwindcss";
@source "./src";

@layer base {
  :root { line-height: 1.5; font-family: "IBM Plex Sans", sans-serif; }
  input, textarea { min-height: 2.375rem; }
}
```

- **`:root`**: preflight puts the line height and font on `html, :host`. Tessera has no element those
  match, and it says nothing.
- **Inputs**: an empty text input with `box-sizing: border-box` (preflight sets it on everything) has
  no height for its line of text, so it is only as tall as its padding and border. Use the height the
  input should have: `2.375rem` suits `py-2 text-sm` with a 1 px border. The same rule applies to Sass
  output that sets `border-box`.

With this set-up and the changes in [Porting the markup](#porting-the-markup), 47 of the 50 Tailwind
boxes were within 1.5 px of Chromium at 1280 px. The other three are transformed elements, whose
boxes the comparison takes before the transform. On the Sass page, with the input rule, 7 of 34
differed: one rotated element and six below a list whose rows are 0.8 px taller.

## What works

- Class names with escapes: `md:flex`, `hover:bg-slate-100`, `w-2/3`, `w-[72px]`, `!mt-2`. A class
  attribute holds 4096 bytes; the rest is cut without a diagnostic.
- Flex, grid (including `span 2 / span 2`), gap, spacing, sizing, borders, radius, rings, shadows,
  typography and colours, including `oklch()` and opacity modifiers such as `text-white/90`.
- Constant `calc()`, `min()`, `max()` and `clamp()` (px, `rem`, numbers, percentages), which is how
  Tailwind 4 writes its spacing scale.
- Breakpoints, and dark mode by media query or by a `.dark` class (`@custom-variant`).
- `hover:`, `focus:`, `focus-visible:`, `active:`, `group-hover:`, `odd:`, `first:`, `last:`
  (states were forced, not produced by a pointer).
- `translate`, `rotate` and `scale` utilities (pixels matched); `skew` values are accepted.
- Sass: nesting, `&`, mixins, variables and loops compile to flat CSS and raised no diagnostic.

## Porting the markup

| Browser habit | In Tessera | Write instead |
| --- | --- | --- |
| Buttons side by side as inline boxes, moved by `text-right` | There is no inline layout; they stack | `flex justify-end gap-2` |
| Margins that collapse | They add | `gap` on the parent |
| `bg-gradient-to-br`, `bg-linear-to-br` (Tailwind 4) | Diagnosed, nothing painted (`in oklab`) | `bg-linear-to-br/srgb` |
| `h-[calc(100%-8px)]`, `calc()` with `em` or `vh` | Diagnosed, no effect | A constant, or flex sizing |
| `border-radius: 50%` | Not drawn, **no diagnostic** | `rounded-full` or `9999px` |
| Lowercase `<form>` | The library `Form`, which needs an import | `<div>`, or import `Form` |

## Other limits

These give no diagnostic unless stated.

- More than four visible layers in one `box-shadow` or `text-shadow`: the extra ones are dropped.
  Transparent placeholder layers, as Tailwind emits, do not count.
- `var(--a,) var(--b,) 16px` (empty fallbacks) in a `margin` or `padding` shorthand is misapplied.
- `aspect-ratio` keeps its ratio on a flex item that a browser would stretch.
- `html`, `:host` and `body` rules of your own have the same problem as preflight's; use `:root`.
- A static `disabled` attribute does not turn on `:disabled` in the design-time preview.
- CSS nesting is diagnosed and skipped. Tailwind 4 nests `@supports` inside some rules (colour opacity);
  the plain declaration beside it applies.

## Diagnostics you should expect

Preflight raises them for properties Tessera does not have: `-webkit-` and `-moz-` spellings,
`tab-size`, `text-decoration: underline dotted` and `inherit`, and
`font-variation-settings: inherit`. The input above raised 15 diagnostics with Tailwind 4 (14 when
minified) and 16 with Tailwind 3, counting the nested `@supports` blocks and one
`calc(100% - 8px)`. Read any diagnostic about your own classes: it names a declaration that has no
effect.
