# SegmentedControl

The tier-3 one-of-many switch of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is a row of segments where exactly one is
chosen — a view mode, a unit, a filter — with the segmented look and the toolbar interaction.

```text
component: SegmentedControl
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/SegmentedControl.tsx, segmented.css)
verified_by: [library_segmented_control]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `value`, `disabled`, `onChange` | section 3 |
| Behavior | One `radio` per option; the caller owns the 1-based `value` | FR1 to FR4 |
| Accessibility | `radiogroup` named by `label`, one roving Tab stop, Left/Right select | AR1 to AR4 |
| Theming | Two targets (`rail`, `segment`); the chosen segment is `tseg-on` | section 6 |
| Compatibility | The selection is a scalar `int`, 1-based | AV1 |

## 2. Intent and ownership

A SegmentedControl is a compact one-of-many choice where all the options should be visible at once:
"Day / Week / Month", "List / Grid". It is `RadioOptions` with a segmented look, and it is not a
Tabs strip (which switches panels) or a DropdownMenu (which hides the options).

- **Owns:** the rail, the segments, the roving focus and the `aria-checked` report.
- **Does not own:** the selection — the caller keeps the 1-based `value` and moves it in `onChange`,
  the same controlled shape `RadioOptions` and `Range` use.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The group's accessible name | Compile error when missing |
| `options` | `string[]` | `[]` | The segments, each a label | An empty list draws an empty rail |
| `value` | 1-based `int` | `1` | The chosen segment; `0` is none | A value past the end checks nothing |
| `disabled` | boolean | false | Every segment is disabled | n/a |
| `onChange` | `(index: int) => void` | none | Reports the chosen 1-based index | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The control MUST render exactly one `radio` per `options` entry, in order, with the entry as its name. | The list is the options; the segments are the list. |
| FR2 | Exactly one segment MUST be checked when `value` is in range; choosing a segment reports its 1-based index. | A one-of-many control reports only a change. |
| FR3 | The group MUST be one roving tab stop: Left/Right move and select (selection follows focus), and Home/End jump. | The radio-group pattern with a horizontal layout. |
| FR4 | `disabled` MUST disable every segment; a disabled segment neither selects nor reports. | A disabled group is inert. |
| AV1 | The selection is a scalar `int`, 1-based, matching `RadioOptions` and `Range`; a string key would need a list-state callback V1 does not have. | One scalar convention across the form controls. |
| PR1 | The control MUST allocate one segment per option, nothing per frame. | A view switch is a one-time cost. |

| State | Carried by | Painted by |
|---|---|---|
| chosen | the segment's `aria-checked="true"`, `tseg-on` | `segment` |
| focus-visible | `:focus-visible` | the rail's focus ring |
| disabled | `aria-disabled`, `tseg-disabled` | `rail` |

| Id | Rule |
|---|---|
| ORD1 | `disabled` beats `value`: a disabled control shows the chosen segment but cannot move it. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The group is a `radiogroup` named by `label`; each segment is a `radio` named by its option. | 4.1.2 |
| AR2 | The checked segment reports `aria-checked="true"`; the others `"false"`. | 4.1.2 |
| AR3 | One Tab stop; Left/Right rove and select; Home/End jump. | 2.1.1 |
| AR4 | The focus ring and the 24 px target are the rail's; a segment never drops below the floor. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `rail` | target | The group box (`tseg`); carries the border and the sunken surface. |
| `segment` | target | One segment (`tseg-seg`); the chosen one is `tseg-on`. |
| `label` | target | The segment's text (`tseg-label`). |

- **Attributes:** `role="radiogroup"`/`role="radio"`, `aria-label`, `aria-checked`, `aria-disabled`.
- **Variables:** `--segmented-radius` (default `var(--radius-md)`).
- **Theme keys:** `base`, `state:on`, `state:disabled`.
- **Tokens read:** `--surface-sunken`, `--surface-raised`, `--border`, `--on-surface`,
  `--on-surface-muted`, `--control-height-compact`, `--radius-md`, `--radius-sm`, focus tokens.

## 7. Relationships

- **Composes:** nothing (it draws its own segments, unlike `RadioOptions` which composes `Radio`).
- **Hooks:** none; the state is the caller's.
- **Families:** Form Controls. Sibling of `RadioOptions` (vertical, unsegmented) and `Tabs`
  (switches panels).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_segmented_control` (one segment per option, the 1-based value) | chosen | Wrong count or index |
| FR3 | Evidence gap: no keyboard test | arrows | Two Tab stops |
| FR4 | Evidence gap: no disabled test | disabled | Selects while disabled |
| AV1 | `library_segmented_control` (the `int` value prop) | all | String key |
| PR1 | Evidence gap: no allocation probe | all | Per-frame allocation |
| ORD1 | Evidence gap: no precedence test | disabled+chosen | Value moves |
| AR1 to AR4 | Evidence gap: no accessibility snapshot | all | Wrong roles, lost focus |

## 9. Current state

`packages/tessera-ui/SegmentedControl.tsx` and `segmented.css` implement the control.
`library_segmented_control` lowers it as a project (it has an `onChange` handler, so the
presentational writer rejects it), assigns identity, validates, generates, and checks the sheet.

Gaps: no keyboard, disabled or precedence test, no accessibility snapshot, no gallery page or theme
golden. It draws its own segments rather than composing `Radio`, so the checked mark and the focus
ring are the rail's, not `Radio`'s.

## 10. Decisions and open questions

- **DEC1:** It is a `radiogroup`, not a `tablist`: it picks a value, it does not switch panels.
- **DEC2:** It draws its own segments (a `View` each) rather than composing `Radio`, because a
  segmented look is a rail, not a stack of independent dots; the trade is that `Radio`'s mark and
  hover treatment are not reused.
- **Open:** whether to compose `Radio` once `Radio` supports a "bare" segment variant, so the
  checked mark and focus ring have one implementation.
