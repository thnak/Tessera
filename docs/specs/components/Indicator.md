# Indicator

The tier-3 selection mark of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the small drawn mark a control puts
inside its box: a check for a checked checkbox, a dot for a selected radio, a dash for the mixed
state. `Checkbox` and `Radio` each draw their own mark today (`tchk-mark` and `trad-dot`); Indicator
is the reusable primitive they can share, and the mark a custom control reaches for.

```text
component: Indicator
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/Indicator.tsx, indicator.css)
verified_by: [library_indicator]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `shape`, `on` | section 3 |
| Behavior | Draws one mark (`check`, `dot`, `dash`) or nothing; `on` picks the drawn or empty state | FR1 to FR3 |
| Accessibility | Always decorative: `role="presentation"`, `aria-hidden`; the control owns role, name and state | AR1, AR2 |
| Theming | Two targets (`box`, `mark`); the colour is the inherited text colour | section 6 |
| Compatibility | A closed `shape` value is never removed in a minor release | AV1 |

## 2. Intent and ownership

An Indicator is the drawn state mark of a control: the check inside a checkbox, the dot inside a
radio, the dash of a mixed state. It is not the control (Checkbox, Radio, Switch own the role, the
name, the keyboard and the hit target), not an Icon (which is a named glyph from the icon set) and
not a StatusDot (which marks a region's state outside a control's box).

- **Owns:** the mark's shape, its size, the "on" and "off" appearance and its colour from the
  inherited text colour.
- **Does not own:** the role, the accessible name, the state (`aria-checked`), the focus ring, the
  hit target or the box (the control draws the box and sets `color`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `shape` | `check`, `dot`, `dash`, `none` | `check` | Which mark to draw | Falls back to `check` with a dev diagnostic |
| `on` | boolean | false | Draws the mark; false leaves the box empty | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | With `on`, the Indicator MUST draw exactly one mark of the `shape`: a rotated tick, a filled circle or a short bar. | One control shows one mark; two would be ambiguous. |
| FR2 | With `on` false, or `shape="none"`, the Indicator MUST draw nothing but keep its box, so the control's layout does not move between states. | A checkbox that shrinks when unchecked would jitter its row. |
| FR3 | The mark's colour MUST be the inherited `currentColor`, so a control that paints its box `--accent` shows a readable `--on-accent` mark. | The control owns the colour; the mark follows it. |
| FR4 | The Indicator MUST NOT be focusable and MUST NOT carry a handler. | The control is the interactive element; the mark is paint. |
| AV1 | A theme may change the mark's size within 10–18 px and the drawn colour; it may not remove a `shape` or make the mark the only signal of the control's state. | The look is themeable; the state distinction is not. |
| PR1 | Rendering an Indicator MUST allocate no per-frame work: it is one box and at most one child `View`. | A list of hundreds of checkboxes carries one per row. |

| State | Carried by | Painted by |
|---|---|---|
| off | the `tind-off` class | `box` (empty) |
| on | the `tind-on` class | `mark` |
| hover | the control's `:hover` (the Indicator has none) | the control |
| disabled | the control's `aria-disabled` | the control |

| Id | Rule |
|---|---|
| ORD1 | `shape="none"` beats `on`: a control that asks for no mark draws none even when the value is checked. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The Indicator is decorative: `role="presentation"` and `aria-hidden="true"`, so it is absent from the accessibility tree. | 1.1.1 |
| AR2 | The control around it announces the state itself (`aria-checked="true"`, `"false"` or `"mixed"`); the Indicator never carries a name. | 4.1.2 |
| AR3 | The mark MUST NOT be the only signal of the state: the control also paints its box (filled vs. outlined) and sets `aria-checked`. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `box` | target | The 14 px mark box; `tind-<shape>` picks the mark. |
| `mark` | target | The drawn mark: `tind-mark-check`, `tind-mark-dot` or `tind-mark-dash` (never the box's shape class). |

- **Attributes:** `role="presentation"`, `aria-hidden="true"`.
- **Variables:** `--indicator-size` (default `14px`).
- **Theme keys:** `base`, `shape:check`, `shape:dot`, `shape:dash`, `state:on`, `state:off`.
- **Tokens read:** the inherited `color` only (the control sets it), so the mark follows
  `--on-accent` inside an accent box and `--on-surface` elsewhere.

## 7. Relationships

- **Composes:** nothing; it is a leaf primitive.
- **Hooks:** none.
- **Families:** Form Controls. Used by `Checkbox` and `Radio` (the next step is to have them
  delegate their inner mark to it) and by any custom control that draws its own box.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_indicator` (the marks are classes the sheet styles) | on, off, each shape | Two marks, or a box that moves |
| FR3 | Evidence gap: no themed golden | on | Unreadable mark in one theme |
| FR4 | `library_indicator` (no handler is declared) | all | Handles input |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | all | Allocates per frame |
| ORD1 | Evidence gap: no precedence test | shape=none + on | Mark drawn |
| AR1 to AR3 | Evidence gap: no accessibility snapshot test | all | Named mark, colour-only state |

## 9. Current state

`packages/tessera-ui/Indicator.tsx` and `indicator.css` implement the primitive: a 14 px box with a
tick, dot or dash in the inherited colour, decorative and never focusable. `library_indicator`
re-lowers the TSX, assigns identity, validates, generates C++ and checks that every class the
component can set has a rule in the sheet.

Gaps against sections 3 to 6:

- **`Checkbox` and `Radio` do not delegate yet.** They still draw `tchk-mark`/`tchk-bar` and
  `trad-dot`/`trad-mark` themselves; switching them to Indicator is a behaviour-neutral follow-up
  that touches their goldens, so it is its own slice.
- **No themed mark colour of its own.** `FR3` relies on the control setting `color`; there is no
  golden proving the mark reads on an accent box in every theme.
- **Marks alone.** Shown on the gallery Layout page (goldens `layout_light` and `layout_dark`). The rendering inside a
  control is for the follow-up that makes Checkbox/Radio delegate.

## 10. Decisions and open questions

- **DEC1:** Indicator is a leaf primitive, not part of each control, so the tick/dot/dash shape and
  the hover treatment have one implementation.
- **DEC2:** The mark is `aria-hidden` and carries no name; the control's `aria-checked` is the
  accessibility contract (AR2).
- **DEC3:** The mark's colour is the inherited `currentColor`, so a control paints the box and the
  mark follows without a colour prop.
- **Open:** whether `Checkbox` and `Radio` should delegate to Indicator now (a golden-changing
  follow-up) or keep their private marks and leave Indicator for new controls.
- **Open:** whether a `size` prop belongs on the Indicator or is inherited from the control's box.
