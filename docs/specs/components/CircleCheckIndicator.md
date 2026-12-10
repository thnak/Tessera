# CircleCheckIndicator

The round check mark that a list row or a step shows when its item is done, written against the [template](_template.md). The catalogue lists it as a `lab` component with no declared parts ([form-controls](../../design/component-catalogue/form-controls.md)), so its anatomy is defined here.

```text
---
component: CircleCheckIndicator
family: Form Controls
tier: 2
status: draft
implementation: complete (packages/tessera-ui/CircleCheckIndicator.tsx, circle-check.css)
verified_by: [library_forms_inputs]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `checked`, `size`, `label` | section 3 |
| Behavior | Draws an empty ring or an accent-filled ring with the shared `Indicator` tick | FR1 to FR3 |
| Accessibility | Decorative by default; `img` named `label` when given | AR1 to AR2 |
| Theming | Parts `tcci`, `tcci-root`; `circle-check.css` | section 6 |
| Compatibility | Class names and the `label` semantics | AV1 |

## 2. Intent and ownership

A done mark in a row is the same circle everywhere. This component owns that circle so rows, steps and checklists do not each redraw it. It composes [Indicator](Indicator.md) for the tick.

- **Owns:** The ring, the fill and the tick for one boolean.
- **Does not own:** The control, role, name and keyboard of the row around it (the row announces its own state); any animation between states.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `checked` | bool | false | Fills the ring and draws the tick | n/a |
| `size` | `md` (20 px), `sm` (16 px) | `md` | Ring diameter | Unknown value draws no size class and the ring has no size |
| `label` | text | `""` | When non-empty the mark is an `img` with that name; otherwise it is `aria-hidden` | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The ring MUST show the filled accent state and the tick together when `checked`. | The state is never color alone. |
| FR2 | The mark MUST NOT be focusable or take a pointer or key handler. | The surrounding control owns interaction. |
| FR3 | With an empty `label` the mark MUST be `aria-hidden`; with a `label` it MUST be an `img` named by it. | Avoids a duplicate announcement next to a row that already says its state. |
| AV1 | A theme may change the diameters, colors and tick, not the on/off meaning. | The state must stay readable. |
| PR1 | The component MUST NOT allocate or relayout the surrounding page per keystroke or per repaint beyond its own subtree. | A form of many fields must stay cheap. |

| State | Carried by | Painted by |
|---|---|---|
| off | `tcci-off` | `circle-check.css` |
| on | `tcci-on`, tick drawn | `circle-check.css` |

ORD1: none; the component has one boolean.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A named mark is an `img`; an unnamed one is hidden from the accessibility tree. | 1.1.1 |
| AR2 | The checked state MUST be visible by fill and tick, not by color alone. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `root` | inherits | The wrapper `tcci-root` |
| `ring` | target | `tcci`, `tcci-md` or `tcci-sm`, plus the state class |
| `tick` | delegatesTo Indicator | The shared check mark |

- **Attributes:** `role` (`img` or `presentation`), `aria-label`, `aria-hidden`.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base` and the state classes of section 4.
- **Tokens read:** `--surface`, `--surface-raised`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--control-height`, `--control-height-compact`, `--control-padding-x`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** `Indicator`.
- **Hooks:** none.
- **Families:** Form Controls (selection marks), beside `Indicator`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 to AR2 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| Interaction rules | Headless expectations in `packages/tessera-ui/_registration/CircleCheckIndicator.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| AV1, PR1 | Evidence gap: no golden or repaint probe | all | Unreadable theme, parent relayout |

## 9. Current state

Implemented as presentational TSX and a sheet. No gap is known beyond the evidence gaps in section 8.

## 10. Decisions and open questions

- **DEC1:** The `lab` role has no declared parts upstream, so the ring and tick are the two parts here.
- **DEC2:** No animation: the engine animates it through the caller's own transition if wanted.
