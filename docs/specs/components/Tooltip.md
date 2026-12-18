# Tooltip

A component spec in the [template](_template.md) format, written against [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4 and built on the declarative overlay element of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md) ([lowering note](../../design/overlay-lowering.md), host semantics in [overlays-and-layers-v1.md](../overlays-and-layers-v1.md)).

```text
component: Tooltip
family: Overlay
tier: 6
status: current
implementation: packages/tessera-ui/Tooltip.tsx, tooltip.css
verified_by: [gallery_wavec_runtime `test_tooltip`; see packages/tessera-ui/_registration/Tooltip.txt]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `text`, `delay`, `side`, Children trigger | section 3 |
| Behavior | Hover or keyboard focus on the wrapped control shows a hint above the trigger (or on `side`) in the tooltip layer | FR1 to FR6 |
| Delay | `fast`, `normal`, `slow`, applied as a stylesheet fade-in delay | FR3 |
| Accessibility | Trigger `aria-describedby` the hint (`role="tooltip"`); no focus taken | AR1 to AR3 |
| Theming | `tooltip.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

A short supplementary description of a control. It is never the only source of a name or of required
information, and it never takes focus.

- **Owns:** the hover and focus state, the hint box and its fade-in.
- **Does not own:** the layer (the host's tooltip layer), the trigger's name and role (the child), colours (the theme).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `text` | string | required | Hint text | n/a |
| `side` | `top`, `bottom`, `start`, `end` | `top` | Which side of the trigger the hint shows on (an expression of `<Overlay>`, ADR-100) | Unknown token keeps `bottom` |
| `delay` | `fast`, `normal`, `slow` | `normal` | Fade-in delay from `--motion-fast`, `--motion-normal`, `--motion-slow` | Unknown class, no delay |
| Children | the trigger | | Wrapped in `ttip-trigger` | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Tooltip MUST be one `<Overlay layer="tooltip" anchor={trigger} side="top" align="center" gap={6} focus="none">`. | ADR-081; tooltips never take focus |
| FR2 | Pointer enter on the trigger MUST show the hint; pointer leave MUST hide it unless the pointer stays inside the `useMenuAim` triangle/hint box or the trigger still holds keyboard focus. | Hover disclosure, issue #1890 grace |
| FR3 | The hint MUST stay transparent until the `delay` passes (stylesheet animation delay); reduced motion MUST show it at once. | No TSX timer in V1 |
| FR4 | Escape MUST hide it (host dismissal calls `onDismiss`, which clears both hover and focus state). | WCAG 1.4.13 dismissible |
| FR6 | Keyboard focus on a wrapped control MUST show the hint; focus leaving MUST hide it, unless the pointer is still over the trigger. Hover and focus are independent booleans and the hint shows while either holds. | Keyboard disclosure (WCAG 1.4.13) |
| FR5 | A hidden Tooltip MUST cost no layer node. | Detached owned subtree |

| State | Carried by | Painted by |
|---|---|---|
| hidden | no host entry | nothing |
| shown | entry in the tooltip layer | `ttip`, `ttip-<delay>` |

AV1: a theme may change colour, radius, padding, type size, motion tokens.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger wrapper MUST carry `aria-describedby` equal to the hint's id, and the hint MUST be `role="tooltip"`. | 1.3.1, 4.1.2 |
| AR2 | The hint MUST NOT take focus and MUST NOT be the only source of information. | 1.4.13 |
| AR3 | The hint SHOULD stay while the pointer is over it. Resolved by issue #1890: the aim geometry uses the hint box even though the tooltip layer takes no hits, so the hint stays while the pointer is over its box or in the triangle toward it. | 1.4.13 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttip-root`, `ttip-trigger` | target | Placeholder and trigger wrapper |
| `ttip`, `ttip-fast`, `ttip-normal`, `ttip-slow` | target | The hint and its delay |

- **Tokens read:** on-surface, surface, radius-md, space-1/2, font-size-label, line-height-label, font-sans, motion-fast/normal/slow, motion-easing-decelerate.

## 7. Relationships

Composes `View`, `Text`; hooks `useRef`, `useState`, `useId`, `useEffect`, `useMenuAim`. Layer: tooltip layer. Pairs with any control.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR1 to FR6, AR1 to AR3 | `gallery_wavec_runtime` `test_tooltip`; `use_menu_aim` geometry/state for the hint box grace; `var()` in `animation-delay` unverified by a test | Hint shows with no delay, takes focus; flickers leaving toward hint |

## 9. Current state and JSX-subset limits

Current, and run headless (see the runtime run at the end of this section). Keyboard focus now shows
the hint: `Focus`/`Blur` generated bindings bubble through ancestors like `Click` (the Tooltip
trigger pattern; see [`common-and-events.md`](../jsx-intrinsics-v1/common-and-events.md) section 4),
so the wrapper's `onFocus`/`onBlur` sees a wrapped control's focus. Hover and focus are independent
booleans (`shown = hovered || focused`), so the pointer leaving while focused (or focus leaving
while hovered) does not hide the hint under the other.

- Issue #1890 added the `useMenuAim` grace: leaving the trigger toward the hint stays up while the pointer is in the triangle or hint box; focus remains independent and leaving the triangle clears only hover.
- The delay is a CSS animation delay, not a timer (no `useTimeout` in the TSX subset): the entry is mounted at once
  and transparent for the delay, so it is in the accessibility tree during it. Escape still dismisses.
- `side` is a prop (ADR-100), read when the hint opens; the host flips it when the side does not fit. It is
  above by default.

**Runtime run (`wavec_runtime_tests`).** Verified: at rest no tooltip entry and the wrapper's `aria-describedby` names the hint id; pointer enter opens one tooltip-layer entry whose `ttip-normal` node carries that id and the text; leave and Escape close it; the layer never holds focus; keyboard focus on the wrapped Save button opens the hint, pointer leave while focused keeps it, and blur closes it. Engine fix that this needed: hover boundary events (`PointerEnter`, `PointerLeave`, `PointerOver`, `PointerOut`) ran only a node's own listeners, never its generated bindings, so no `onPointerEnter` or `onPointerLeave` handler ever ran; `hover_dispatch.cpp` now runs the bindings of the target node (Target only, like every non-click event). The `fast` and `slow` delay classes are not on the page and are not covered.

## 10. Decisions and open questions

- DEC1: wrap the trigger (Children) rather than take a ref prop, which is unspecified.
- DEC2: hover and focus are independent booleans (`shown = hovered || focused`), so neither
  dismisses the hint while the other still holds.
- DEC3 (issue #1890): AR3's hover grace uses the hint box through the aim geometry, not pointer hits; the tooltip layer still takes no hits.
- Open: a timer hook.
