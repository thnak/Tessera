# Porting `sx` styles to a stylesheet

How to move MUI-style `sx` and emotion objects to Tessera: a stylesheet class for what is static, a
theme token for what comes from the palette, and a CSS custom property for what depends on state or
props ([ADR-113](../../decisions/ADR-113-dynamic-style-values-via-custom-properties.md)).

## 1. Dynamic values: custom properties

`style` keys must be known at compile time, so a dynamic value goes in a quoted custom property and
the stylesheet reads it:

```tsx
const [percent, setPercent] = useState<number>(0);
<View className="bar" style={{ "--fill": percent }} />
```

```css
.bar { width: var(--fill, 0); }
.bar:hover { opacity: 0.9; }
```

- A number is written bare and a length property reads it as px. A string is written verbatim
  (`"--accent": color`).
- The property inherits: set it on a parent and any descendant rule may read it.
- Always give `var()` a fallback when the property can be unset.
- A change marks only the style domain, and only when the text changed; static frames stay idle.
- A dynamic value for a single table property needs no custom property: `style={{ width: w }}` works.

## 2. `tessera sx-classify`

```text
tessera sx-classify card.sx.txt --class card
```

The input is the text of the object (`{ p: 2, bgcolor: 'primary.main' }`) or of the callback
(`(theme) => ({ ... })`). The output is the class rule, the `style` attribute for the dynamic values,
and the theme tokens the rule reads. Exit code 0 means everything was classified, 1 means some
entries need manual work (they are also written into the CSS as comments), 2 means the input did not
parse.

| `sx` entry | Output |
|---|---|
| `display: 'flex'`, `opacity: 0.8` | the declaration as written (a number is px unless the property is unitless) |
| `p: 2`, `mt: 1`, `gap: 2` | the 8px spacing unit applied: `padding: 16px` |
| `width: 0.5` | a fraction at most 1 on a size property is a percentage: `50%` |
| `px`, `py`, `mx`, `my`, `bgcolor` | the two longhands, or `background-color` |
| `bgcolor: 'primary.main'`, `color: theme.palette.text.secondary` | `var(--accent)`, `var(--on-surface-muted)` (section 3) |
| `theme.spacing(3)` | `24px` |
| `alpha(theme.palette.primary.main, 0.1)` | `color-mix(in srgb, var(--accent) 10%, transparent)` |
| `theme.shape.borderRadius` | `var(--radius-md)` |
| `width: w`, `color: on ? a : b` | `width: var(--sx-width)` and `style={{ "--sx-width": w }}` |
| `{ xs: 1, md: 3 }` | the `xs` value in the base rule, the others in `@media (min-width: 900px)` |
| `'&:hover': {...}`, `'& .child': {...}` | `.card:hover`, `.card .child` rules |
| `'@media (min-width:600px)': {...}` | the same media query around the rule |
| `...rest`, `[key]: v`, unknown callbacks | manual work, listed |

## 3. MUI palette to theme token

The bundled themes ([ADR-064](../../decisions/ADR-064-astryx-style-component-system.md)) already define
the tokens most palette paths mean, so the classifier maps those to them. A path with no bundled
token keeps the mechanical name (`--color-<group>-<shade>` in kebab case) and the report marks it
`(define in the project theme)`; an undefined token resolves as `unset` and reports
`TESSERA_CSS_UNRESOLVED_VAR` ([theme source](../specs/theme-source-v1.md)).

| MUI | Token (bundled) |
|---|---|
| `primary.main`, `.dark`, `.light`, `.contrastText` | `--accent`, `--accent-pressed`, `--accent-hover`, `--on-accent` |
| `error.main`, `.dark`, `.contrastText` | `--danger`, `--danger-pressed`, `--on-danger` |
| `warning.main`, `.contrastText`; `success.main`, `.contrastText` | `--warning`, `--on-warning`; `--success`, `--on-success` |
| `text.primary`, `text.secondary` | `--on-surface`, `--on-surface-muted` |
| `background.default`, `.paper` | `--surface`, `--surface-raised` |
| `action.hover`, `action.selected` | `--surface-hover`, `--accent-subtle` |
| `divider` | `--border` |
| `theme.shape.borderRadius` | `--radius-md` |
| `secondary.*`, `info.*`, `grey.100` ... `grey.900`, `text.disabled`, `action.disabled`, the other shades | `--color-<group>-<shade>`, defined by the project theme |

## 4. A whole project

```text
tessera sx-classify --project src [--out .sx-port]
```

Walks every `.tsx` under the directory (skipping `node_modules`), classifies each `sx={...}` attribute and
writes, under `--out` (default `<dir>/.sx-port`), `<file>.tsx.ported.tsx` with each attribute replaced by
`className="<file>-sx-<n>"` plus the `style` attribute for its dynamic values, and one `sx-port.css`. The
sources are never modified. The summary lists the tokens to define, the entries that need manual work
and the elements that already had a `className` or `style` (merge those by hand). Exit code 1 means
there is manual work.

## 5. Limits

- The classifier reads text, not JavaScript: a callback it cannot map, a spread or a computed key is
  reported, never guessed.
- A dynamic value on a spacing or size property is a final length; the classifier flags it because MUI
  would scale or fractionalise a number.
- Conditional objects (`cond && { ... }`) need two classes selected by `className`; they are manual.
