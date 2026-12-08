# Porting `sx` styles to a stylesheet

How to move MUI-style `sx` and emotion objects to Tessera: a stylesheet class for what is static, a
theme token for what comes from the palette, and a CSS custom property for what depends on state or
props ([ADR-112](../../decisions/ADR-112-dynamic-style-values-via-custom-properties.md)).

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
| `bgcolor: 'primary.main'`, `color: theme.palette.text.secondary` | `var(--color-primary-main)`, `var(--color-text-secondary)` |
| `theme.spacing(3)` | `24px` |
| `alpha(theme.palette.primary.main, 0.1)` | `color-mix(in srgb, var(--color-primary-main) 10%, transparent)` |
| `theme.shape.borderRadius` | `var(--shape-border-radius)` |
| `width: w`, `color: on ? a : b` | `width: var(--sx-width)` and `style={{ "--sx-width": w }}` |
| `{ xs: 1, md: 3 }` | the `xs` value in the base rule, the others in `@media (min-width: 900px)` |
| `'&:hover': {...}`, `'& .child': {...}` | `.card:hover`, `.card .child` rules |
| `'@media (min-width:600px)': {...}` | the same media query around the rule |
| `...rest`, `[key]: v`, unknown callbacks | manual work, listed |

## 3. MUI palette to theme token

The name is mechanical: drop `theme.palette.`, join the path with `-` in kebab case and prefix
`--color-`. Define every name the classifier lists in the project theme
([theme source](../specs/theme-source-v1.md)); an undefined token resolves as `unset` and reports
`TESSERA_CSS_UNRESOLVED_VAR`.

| MUI | Token |
|---|---|
| `primary.main`, `.light`, `.dark`, `.contrastText` | `--color-primary-main`, `-light`, `-dark`, `-contrast-text` |
| `secondary.*`, `error.*`, `warning.*`, `info.*`, `success.*` | the same four shades per group |
| `text.primary`, `.secondary`, `.disabled` | `--color-text-primary`, `-secondary`, `-disabled` |
| `background.default`, `.paper` | `--color-background-default`, `-paper` |
| `action.hover`, `.selected`, `.disabled` | `--color-action-hover`, `-selected`, `-disabled` |
| `grey.100` ... `grey.900` | `--color-grey-100` ... `--color-grey-900` |
| `divider` | `--color-divider` |
| `theme.shape.borderRadius` | `--shape-border-radius` |

## 4. Limits

- The classifier reads text, not JavaScript: a callback it cannot map, a spread or a computed key is
  reported, never guessed.
- A dynamic value on a spacing or size property is a final length; the classifier flags it because MUI
  would scale or fractionalise a number.
- Conditional objects (`cond && { ... }`) need two classes selected by `className`; they are manual.
