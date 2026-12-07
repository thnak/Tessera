# Toast

A component spec in the [template](_template.md) format (ADR-064 item 4). A Toast is a short,
transient status message that appears above the page, never takes focus, and removes itself. It is
the visual half of a notification the application already decided to show.

```text
component: Toast
family: Feedback and Status
tier: 6
status: draft
implementation: none
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `title`, `description`, `variant`, `duration`, `actionLabel`, `onAction`, `closable`, `onDismiss` | section 3 |
| Behavior | Announced, never focused, auto-dismisses after `duration`; an action extends the time | FR1 to FR7 |
| Queue | Several toasts stack; the queue policy is not decided yet | FR8, ORD2 |
| Accessibility | Role `alert` with `aria-live="polite"`, a name, no focus change, no focus target | AR1 to AR6 |
| Theming | One box target and three region targets; the variant is a class | section 6 |
| Compatibility | A part name or a closed value is never removed in a minor release | AV1 |

## 2. Intent and ownership

A Toast confirms what already happened ("Saved", "Copied") or reports a non-blocking failure. It is
not an inline message (Banner), a question that needs an answer (Dialog, AlertDialog) or a persistent
activity (LiveCapsule).

- **Owns:** its regions, its own dismissal timer and the `duration`/action logic, its variant and
  its close affordance.
- **Does not own:** the layer, placement and the live-region attribute (the toast layer of
  `OverlayHost`); the queue, the priority and which toast to show (the application, because the
  queue policy is undecided); what the action does (the caller's handler).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `title` | text | required | The one-line message and the accessible name | Compile error when missing |
| `description` | text | none | An optional second line | n/a |
| `variant` | `info`, `success`, `warning`, `danger` | `info` | Intent; also selects the icon | Falls back to `info` with a dev diagnostic |
| `duration` | number (seconds) | `5` | How long it stays up; `0` means it stays until dismissed | Negative falls back to the default with a dev diagnostic |
| `actionLabel` | text | none | An optional inline action | n/a |
| `onAction` | `() => void` | none | Runs when the action is pressed; the Toast stays open by default | n/a |
| `closable` | boolean | true | Whether a close control is shown | n/a |
| `onDismiss` | `(reason) => void` | required | Called when the Toast is leaving; `reason` is `timeout`, `action`, `close` or `host` | Compile error |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Toast MUST open in the toast layer (`OverlayLayer::Toast`), which never takes focus and never dismisses what is below it. | A status message must not steal a keystroke or a click. |
| FR2 | A Toast MUST NOT be the focus target on open, and focus MUST NOT move when it appears, changes or leaves. | Focus loss on an unrelated status is a WCAG 2.4.3 defect. |
| FR3 | After `duration` seconds a Toast MUST dismiss itself and call `onDismiss("timeout")`. `duration: 0` MUST NOT auto-dismiss. | Transient means transient; a sticky toast becomes a Banner. |
| FR4 | The timer MUST be a deadline on the runtime clock, not a thread, a wall clock or a busy poll; it MUST be cancelled when the Toast closes or the window loses the frame. | Determinism (behavior-hooks-v1 section 8 rule 4) and no work while idle (ADR-019). |
| FR5 | An action press MUST call `onAction` once and MUST NOT dismiss the Toast unless the caller closes it; a close press MUST call `onDismiss("close")` and request close. | An action may need to be read and undone; the caller owns whether the toast goes. |
| FR6 | The `duration` countdown SHOULD pause while the pointer is over the Toast and the window is focused. | A user reading a toast should not lose it. |
| FR7 | A Toast that appears while another is open MUST stack in the toast layer, ordered by `(priority, open order)`; it MUST NOT replace or reorder the one below. | The host already orders entries; a component must not reimplement it. |
| FR8 | The library MUST NOT own a queue until the queue policy is decided (overlays section 9). Several Toasts are the application's, each opened explicitly. | A queue with an undecided policy would be a silent API. |

| State | Carried by | Painted by |
|---|---|---|
| pending | Entry recorded, not mounted | nothing |
| open | Content root, role `alert`, `aria-live="polite"` | `base`, `variant:x` |
| hovered (countdown paused) | `:hover` on the box | `base` |
| actionable | Action and/or close control present | `action`, `close` |
| leaving | Entry closing; `onDismiss` already called | `base` (until unmount) |
| closed | No entry and no toast layer node | nothing |

| Id | Rule |
|---|---|
| ORD1 | `duration: 0` beats the timer: no auto-dismiss, only an explicit close or the host. |
| ORD2 | If a queue policy is added later, it owns preemption; the Toast MUST NOT preempt another. |
| ORD3 | A close that arrives while the Toast is already leaving MUST be a no-op; `onDismiss` MUST fire once. |
| AV1 | A theme may change colour, radius, shadow, the icon and the placement-derived offsets. It may not change the layer, the no-focus rule, role or live politeness. |
| PR1 | An open Toast MUST allocate nothing per frame; the countdown is a compared deadline. |
| PR2 | A Toast MUST NOT relayout the page; it is placed in a window-filling layer and overlays the base. |
| PR3 | With no Toast open, the toast layer MUST not exist and the loop MUST idle with zero presents (`OverlayHost` creates layers on first use). |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content root has role `alert` and `aria-live="polite"` (the host sets both on the toast layer). An explicit `alert` role is assertive by default, so the explicit `polite` MUST win for a non-error toast. | 4.1.3 |
| AR2 | The Toast MUST have an accessible name from `title`; a nameless Toast is a compile error. | 4.1.2 |
| AR3 | A Toast MUST NOT be focusable and MUST NOT contain the initial focus of the page. Its action and close control are reachable only by normal Tab order. | 2.4.3 |
| AR4 | A repeated identical message SHOULD be coalesced or suppressed rather than announced twice; the announcement queue already drops a consecutive duplicate. | 4.1.3 |
| AR5 | The pause on hover (FR6) MUST NOT trap keyboard users out of dismissal: a closable Toast MUST expose a keyboard-reachable close action, which also pauses the timer. | 2.1.1, 2.2.1 |
| AR6 | Text MUST meet 4.5:1 and any icon-only control MUST have a name and a 24 by 24 px target. | 1.4.3, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `toast` | target | The box inside the host content root; carries the variant class. |
| `icon` | inherits | The variant glyph; `currentColor`. |
| `body` | target | Holds the title and description. |
| `title` | target | The one-line message; the accessible name source. |
| `description` | target | The optional second line. |
| `action` | delegatesTo Button | The inline action is a ghost Button, so target size and focus ring are Button's. |
| `close` | delegatesTo Button | The close control is a ghost, icon-only Button. |
| close glyph | none (reason: intentional) | A decorative icon inside a named Button; not content. |
| countdown | none (reason: intentional) | Not painted; the spec exposes no urgency indicator. |

- **Attributes:** `data-variant` is the ADR-064 item 5 spelling, but `data-*` is rejected by the JSX
  subset today, so the variant is a class suffix (`ttst-danger`). The live attribute is set by the
  host, not the component.
- **Variables:** `--toast-max-width` (default from `--size-container-sm`), `--toast-padding`,
  `--toast-gap`, `--toast-offset` (distance from the window edge through the placement gap).
- **Theme keys:** `base`, `variant:info`, `variant:success`, `variant:warning`, `variant:danger`.
- **Tokens read:** `--color-status-*` and their `on-` forms, `--color-background-surface`,
  `--color-text-primary`, `--radius-container`, `--shadow-high`, `--spacing-*`, focus tokens.

## 7. Relationships

- **Composes:** Icon, Button, Text.
- **Hooks:** `useAnnounce` is the imperative alternative for a message that has no element; the
  Toast uses the live region the layer already provides and does not call the hook as well (double
  announcement is AR4's defect). No behavior hook implements a toast timer today.
- **Layer:** the toast layer of `OverlayHost`, placed with a window anchor (a top- or
  bottom-centre `OverlayPlacement`, `overlays-and-layers-v1` section 10.2). The TSX surface is
  [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md) (`layer="toast"`), Proposed.
- **Families:** Feedback and Status and Overlay, tier 6 (ADR-064 item 3). Distinct from LiveCapsule,
  which is a persistent activity surface in the same layer.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | Evidence gap: no Toast. Host half: `overlay_host` (`test_layer_order_and_hit_testing`) | open | Base click lost behind a toast |
| FR2 | Evidence gap: no Toast. Host half: `overlay_host` (`test_non_modal_focus_and_restore`, "a tooltip never takes focus"); the toast layer is host policy, not a test | open | Focus moves on show |
| FR3 | Evidence gap: no timer; `Instance::tick` has no caller outside `clipboard_copy` | open | Stays forever |
| FR4 | Evidence gap: no Toast timer; `clipboard_copy` (`test_feedback_clears_after_the_window`) proves the deadline pattern only | open | Clears on wall clock or not at all |
| FR5 | Evidence gap: no Toast | actionable | Action dismisses without `onAction` |
| FR6 | Evidence gap: no hover-pause policy or test | hovered | Toast vanishes while read |
| FR7 | Evidence gap: no Toast. Host half: `overlay_host` (`test_priority_inside_a_layer`) | two toasts | Newest replaces oldest |
| FR8 | Evidence gap: no queue exists and no policy is decided | n/a | A hidden queue ships |
| ORD1 | Evidence gap: no Toast | open, `duration: 0` | Auto-dismisses |
| ORD2 | Evidence gap: no queue | n/a | Preemption by a Toast |
| ORD3 | Evidence gap: no Toast. Host half: `overlay_host` (`test_handle_lifetime_and_close_if`) | closing | Two dismiss callbacks |
| AR1 | Evidence gap: no Toast. Host half: `overlay_dismiss` (`test_flip_and_safe_area`, "a toast is a polite live region") and `a11y_live` (`resolution`) | open | Read as assertive or not at all |
| AR2 | Evidence gap: no Toast; no compile-time name check | open | Nameless alert |
| AR3 | Evidence gap: no Toast | open | Toast takes focus |
| AR4 | Evidence gap: no component-level coalescing test; `announce` covers the queue's duplicate rule | repeated | Repeated announcement |
| AR5 | Evidence gap: no hover-pause policy | hovered, keyboard | Keyboard cannot dismiss |
| AR6 | Evidence gap: no Toast; Button target-size test does not exist either | open | Contrast or target failure |

## 9. Current state

No `Toast.tsx` exists. The toast layer itself works: `OverlayHost` creates it lazily, gives it
`role="alert"` and `aria-live="polite"`, and never lets it take focus or dismiss what is below it
(`src/ui/scene/overlay_host.cpp`), and the toast layer is proven by `overlay_host`
(`test_layer_order_and_hit_testing`, `test_modal_semantics`) and `a11y_live`. Placement is a pure
function (`overlay_placement`), so a top-centre toast is a window-anchored `OverlayPlacement`.

Gaps against this spec:

- **No TSX surface.** No `<Overlay>` lowering (#1059) and ADR-081 is Proposed. Same blocker as
  Dialog; without it no Toast can open.
- **No auto-dismiss timer from TSX.** The hook manifest has no timer hook, and `useAnimator` /
  `useEntryAnimation` (ADR-064 item 7, "needs an engine feature") do not exist. A deadline-based
  behavior is the plausible implementation (the `clipboard_copy` pattern), but **`Instance::tick`
  has no caller anywhere**: `emit_behaviors.cpp` emits no call to it and `HostBehaviorBinding`
  (`include/tessera/app/behavior_binding.hpp`) forwards attach, refresh and detach but not frame
  time, so a deadline would never be observed in a running app. The `clipboard_copy` tests call
  `ClipboardCopy::tick` directly, which is why the gap has not shown up. This is an engine gap in
  the behavior seam, not a Toast decision; it also means `clipboard_copy`'s "Copied" label never
  clears in a real app. No issue yet — file before implementation.
- **Enter/exit animation is not available.** A toast that should slide or fade in needs
  `@starting-style`/`transition-behavior: allow-discrete` for entry and an exit transition that runs
  before unmount; none exists (issue #1313 names `@starting-style` and `allow-discrete` as missing,
  and AnimatePresence has no implementation, #1319). This spec does not require animation: a toast
  may appear and disappear without motion, and reduced motion is then trivially satisfied.
- **Fragment: `data-*` rejected** (ADR-064 item 5's `data-variant` is unwritable; the JSX subset
  rejects `data-*`); **`aria-live` is a TSX expression prop since issue #1077**, but the toast's live attribute is
  still set by the host (fine for a toast, which opens through the layer, but it means the component cannot set
  it when rendered inline in a test).
- **The scrim/box is host-owned.** As with Dialog, the content root is a host node with a class and
  no part, so `::part(toast)` cannot target it; only the component's own child box can be a target.
- **The queue policy is undecided** (overlays section 9: "Toast queue/priority policy (library; no
  decision yet)"). FR8 records the deliberate absence rather than inventing one.

## 10. Decisions and open questions

- **DEC1:** A Toast is the toast layer's tenant, not an inline `display:none` node: the layer already
  gives the no-focus, live-region and ordering guarantees.
- **DEC2:** It is imperative-from-the-app (an entry the app opens) rather than a declarative
  always-rendered node, because a toast exists for a bounded time; the declarative `<Overlay>` is the
  mechanism, not a rendered `<Toast>` in the page tree.
- **DEC3:** `duration` is seconds with `0` meaning sticky; this is one rule, not a separate
  `sticky` prop.
- **DEC4:** The action does not auto-dismiss; the caller decides (FR5). A "Copied" toast with an
  "Undo" action must survive long enough to be undone.
- **DEC5:** The library owns no queue until the policy is decided; exposing a half-queue would be a
  compatibility trap (FR8, ORD2).
- **DEC6:** Animation is not required for correctness; this spec ships a non-animated Toast first
  and adds motion when the engine can express an exit transition (issue #1313, #1319).
- **Open:** where the queue lives if the library gets one (a host like `LiveCapsuleHost`, or the
  app); whether `duration` is per-toast or a theme/token default; whether toasts may be
  assertive for `variant: danger` (AR1 currently forces polite); whether hover-pause is a
  component rule or a host input policy.
