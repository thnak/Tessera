# Resizable

A box with a drag and keyboard handle that changes its size, per the [Layout catalogue row](../../design/component-catalogue/layout.md) (parts: Handle, Grip pill, Grab zone).

```text
---
component: Resizable
family: Layout
tier: 3
status: draft
implementation: complete (packages/tessera-ui/Resizable.tsx, resizable.css)
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `size`, `min`, `max`, `step`, `edge`, `orientation`, `controlled`, `onResize`, `children` | section 3 |
| Behavior | Drag or arrows change the size within `[min, max]` | FR1 to FR5 |
| Accessibility | Handle is a focusable `slider` | AR1, AR2 |
| Theming | Five targets | section 6 |
| Compatibility | Sizes are px; a unit form is additive | DEC2 |

## 2. Intent and ownership

Side panels and split views need a user-set size. Resizable owns the handle and the clamped size, not the layout around it.

- **Owns:** the size state (or the request when controlled), the handle, pointer and keyboard.
- **Does not own:** persisting the size (the caller stores it), collapse thresholds, or sibling reflow.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the handle | n/a |
| `size` | int px | `240` | Initial (or controlled) size | Clamped to `[min, max]` |
| `min`, `max` | int px | `80`, `640` | Bounds | `max < min` pins to `min` |
| `step` | int px | `16` | Arrow key step | n/a |
| `edge` | `end`, `start` | `end` | Side the handle sits on | Unknown acts as `end` for direction |
| `orientation` | `horizontal`, `vertical` | `horizontal` | Which dimension changes | Unknown acts as horizontal |
| `controlled`, `onResize` | bool, callback | `false`, none | Caller-owned size; callback reports every change | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The size MUST always be clamped to `[min, max]`. | A drag past a bound must not escape it. |
| FR2 | A drag MUST change the size by the pointer offset inside the handle (incremental), reversed for `edge="start"`. | The handle moves with the size, so offsets are relative. |
| FR3 | Arrow keys MUST step by `step` toward the grow/shrink direction; Home and End MUST jump to `min` and `max`. | Keyboard parity with a drag. |
| FR4 | Controlled, the component MUST show `size` and only report through `onResize`. | The caller owns the truth. |
| FR5 | `onResize` MUST fire only when the size changes. | No redundant updates. |
| AV1 | A theme may widen the grab zone or restyle the grip; it may not remove the handle. | Reachability. |
| PR1 | Handlers allocate nothing beyond state updates. | Drags run per pointer event. |

| State | Carried by | Painted by |
|---|---|---|
| idle | class `tres-handle-idle` | `handle` |
| dragging | class `tres-handle-active` | `handle` |
| focus-visible | `:focus-visible` | `handle` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The handle is a focusable `slider` named by `label` with `aria-valuenow`, `aria-valuemin` and `aria-valuemax` in px. | 4.1.2 |
| AR2 | The grab zone is at least 12 px wide; a theme SHOULD raise it to 24 px for touch. | 2.5.8 |
| AR3 | The grip is not the only affordance; the handle has a focus ring. | 1.4.11 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Handle | target | `tres-handle` |
| Grab zone | target | `tres-grab` |
| Grip pill | target | `tres-grip` |
| `container`, `body` | target | `tres`, `tres-body` |

- **Attributes:** `aria-valuenow`, `aria-valuemin`, `aria-valuemax` on the handle.
- **Variables:** none yet.
- **Theme keys:** `base`, `orientation:vertical`.
- **Tokens read:** `--border`, `--border-width`, `--accent`, `--on-surface-muted`, `--focus-ring`, `--radius-md`.

## 7. Relationships

- **Hooks:** `useState`. **Families:** Layout. Pairs with Sidebar and panels.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 | `library_layout_utility` (lowers with pointer and key handlers, validates) | idle, dragging | Lowering error |
| AR2, AR3, AV1, PR1 | Evidence gap: no pointer-drag scene test | all | Wrong direction or no clamp |

## 9. Current state

Implemented. A drag on the grip is tested in `gallery_slider_pointer`; the captured pointer keeps the drag going outside the handle. A right-to-left page mirrors the handle too, which keeps the drag's sense. Gap: the arrow keys keep their left-to-right sense there.

## 10. Decisions and open questions

- **DEC1:** offsets are incremental, because the handle moves with the size.
- **DEC2:** px only in V1.
- **Open:** right-to-left arrow keys, and a `Splitter` two-pane form.
