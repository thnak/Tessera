# Toast

A component spec in the [template](_template.md) format (ADR-064 item 4). A Toast is a short, transient
status message that appears above the page, never takes focus, and removes itself. It is the visual
half of a notification the application already decided to show.

```text
component: Toast (ToastCard, ToastRegion, ToastRegionBottom)
family: Feedback and Status
tier: 6
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{ToastCard,Toast,ToastRegion,ToastRegionBottom}.tsx, toast.css
verified_by: [library_calendar_toast (lowers, validates, generates; pending registration), toast_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `title`, `description`, `variant`, `placement`, `duration`, `actionLabel`, `onAction`, `closable`, `closeLabel`, `onDismiss(reason)` | section 3 |
| Behavior | Opens in the toast layer, never focused, auto-dismisses after `duration`, pauses on hover and focus | FR1 to FR8 |
| Trigger | The app owns a bool per toast and renders `Toast` or a `ToastRegion` of cards; no service, no queue | FR8, DEC2 |
| Accessibility | Polite live region from the layer, named card, no focus change | AR1 to AR6 |
| Theming | `toast.css`, tokens only; the variant is a class | section 6 |

## 2. Intent and ownership

A Toast confirms what already happened ("Saved", "Copied") or reports a non-blocking failure. It is not
an inline message (Banner), a question (Dialog) or a persistent activity (LiveCapsule).

- **Owns:** the card (glyph, title, description, action, close), the dismiss timer, the variant look.
- **Does not own:** the layer, placement, live region and no-focus rule (`OverlayHost`, ADR-081
  `<Overlay layer="toast">`); safe-area insets, because the toast layer is placed inside the
  window's safe viewport; the queue and which toast shows (the app); what the action does.

## 3. Public concepts

Three entry points share one card (`ToastCard`, also usable inline in a page or a test).

| Component | Use |
|---|---|
| `Toast` | One toast. `open` is its flag; `placement` is `top` (default) or `bottom`, centred on the window |
| `ToastRegion` | A column of `ToastCard`s at the top edge, in the Children slot; `open` is true while any card renders; `label` names the group |
| `ToastRegionBottom` | The same column at the bottom edge |

| Prop | Type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | The toast is up (Toast, regions) | n/a |
| `title` | string | required | The one-line message and the accessible name | n/a |
| `description` | string | empty | A second line; empty draws nothing | n/a |
| `variant` | `info`, `success`, `warning`, `danger` | `info` | Glyph and border color | Unknown class, no color, glyph `i` |
| `placement` | `top`, `bottom` | `top` | Window edge (Toast only) | Treated as `top` |
| `duration` | float seconds | `5.0` | Time before auto-dismiss; 0 or less is sticky | Sticky |
| `actionLabel`, `onAction` | string, `() => void` | empty, none | Inline ghost Button; empty draws nothing | n/a |
| `closable`, `closeLabel` | bool, string | true, `Dismiss` | Close Button and its name | n/a |
| `onDismiss` | `(reason: int) => void` | required | 1 timeout, 2 close, 3 host | n/a |

The reason is an `int` code because a callback prop carries only an int, float or bool.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Toast MUST open in the toast layer, which never takes focus and never dismisses what is below. | A status must not steal a key or click |
| FR2 | A Toast MUST NOT take focus on open, change or leave. | WCAG 2.4.3 |
| FR3 | After `duration` seconds the card MUST call `onDismiss(1)`; `duration <= 0` MUST NOT auto-dismiss. | Transient means transient |
| FR4 | The timer MUST be the `ttst-life` stylesheet animation on the card, ended by `onAnimationEnd`: no thread, no wall clock, no poll. | Determinism, idle |
| FR5 | An action press MUST call `onAction` once and MUST NOT dismiss; a close press MUST call `onDismiss(2)`. The caller sets its flag false. | The caller owns removal |
| FR6 | The countdown MUST pause while the pointer is over the card or focus is inside it (`animation-play-state: paused` on `:hover`, `:focus-within`). | A reader must not lose it |
| FR7 | Toasts of one `ToastRegion` MUST stack in written order and never reorder. Separate `Toast`s are separate entries and overlap. | The layer orders entries, it does not lay them out |
| FR8 | The library MUST NOT own a queue. The app holds the flags. | Queue policy undecided |
| FR9 | With reduced motion the timer is off and the toast stays until closed; a toast with `closable` false and reduced motion has no exit. | The runtime clamps animations to an instant, which would dismiss unread |

Recipe (one toast): `const [saved, setSaved] = useState<bool>(false);` then
`<Toast open={saved} title="Saved" variant="success" onDismiss={(r: int) => setSaved(false)} />`, and the
trigger calls `setSaved(true)`. Setting the flag true again while true does nothing, so to re-show a
toast the app sets it false first (a new message is a new flag or a title change).
Recipe (stack): `<ToastRegion open={a || b}>{a && <ToastCard ... />}{b && <ToastCard ... />}</ToastRegion>`.

| State | Carried by | Painted by |
|---|---|---|
| timed | `ttst-timed` | animation running |
| sticky | `ttst-sticky` | no animation |
| paused | `:hover`, `:focus-within` | animation paused |
| variant | `ttst-info`, `-success`, `-warning`, `-danger` | border, glyph color |

ORD1: `duration <= 0` beats the timer. ORD2: a close and a timeout in the same frame may both fire; the
caller's setter is idempotent.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The layer content root is role `alert` with `aria-live="polite"` (host-set); the card adds no second live region. | 4.1.3 |
| AR2 | The card MUST be a `group` named by `title`. | 4.1.2 |
| AR3 | The card MUST NOT be focusable; the action and close Buttons are reached by Tab. | 2.4.3 |
| AR4 | A closable toast MUST have a keyboard-reachable close Button, which also pauses the timer (focus-within). | 2.1.1, 2.2.1 |
| AR5 | Text meets 4.5:1 (surface tokens); the close Button keeps Button's target size. | 1.4.3, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Notes |
|---|---|
| `ttst-host` | Wrapper that draws nothing (an `Overlay` cannot be a root) |
| `ttst`, `ttst-<variant>`, `ttst-timed`, `ttst-sticky` | The card |
| `ttst-icon`, `ttst-body`, `ttst-title`, `ttst-description`, `ttst-action`, `ttst-close` | Regions |
| `ttr`, `ttr-top`, `ttr-bottom` | Region column |

- **Tokens read:** surface-raised, on-surface, on-surface-muted, border-width, radius-md, accent,
  success, warning, danger, shadow-floating-*, font tokens, space-2/3. Literal widths: min 280, max 420 px.
- **Keyframes:** `ttst-life` (opacity 1 to 1) exists only to run the clock; the inline `animation-duration`
  carries `duration`.

## 7. Relationships

Composes `Button`, `Text`, `View`, `<Overlay>` (ADR-081). Hooks: `useState` only. Sibling of Banner.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| Lowering, validation, codegen | `library_calendar_toast` (tests/unit/library_calendar_toast_tests.cpp, pending registration) | does not compile |
| FR1-FR9, AR1-AR5 | Evidence gap: gallery headless test pending registration (expectations in _registration/Toast.txt) | timer never fires, focus moves |

## 9. Current state

Implemented, and run headless (see the runtime run at the end of this section). Known gaps:

- **No service or hook to raise a toast.** `<Overlay>` is declarative and a component cannot take a
  component as a value, so the app keeps a flag. A `ToastService` with an imperative `show()` needs a
  timer hook or an engine-side queue (undecided, FR8).
- **`onDismiss` carries an int**, not a reason string (scalar callbacks are int, float or bool).
- **Overlay props are literals**, so `placement` is two `Overlay`s in `Toast` and two components for
  regions (one `{children}` slot per component).
- A no-op opacity animation does reach `onAnimationEnd`, and the `:hover` pause holds; the resume after
  a hover does not work (see the runtime run below).
- No enter/exit motion (issues #1313, #1319).
- Safe-area defaults come from `OverlayHost::place()` inside the host's safe viewport (issue #301);
  the card adds no second padding.

**Runtime run (`wavec_runtime_tests`; time is the host frame deltas).** Verified: Save opens one toast-layer entry with a `group` named by the title and the `ttst-timed` class, focus does not move; still open at 3.9 s, dismissed with `onDismiss(1)` after 4.0 s (frames of 1/60 s through `AppHost`), so the no-op `ttst-life` keyframes do reach `onAnimationEnd`; hovering the card holds the timer for 10 s; Dismiss and Undo reach their callbacks. Component fix: `.ttst-timed` now uses the `animation-*` longhands. Engine findings: (1) `parse_style_animations` parses the `animation` shorthand wholesale and reads `animation-duration` and the other longhands only when `animation-name` is set, so the inline `animation-duration` of the `duration` prop was ignored next to a shorthand (the toast closed at the stylesheet's 5 s); (2) an animation paused by `.ttst-timed:hover` never resumes after the pointer leaves, although the computed `animation-play-state` is unset again, so a toast that was hovered stays open; `apply_style_play_state` is only called from tests. The resume is therefore not asserted. Reduced motion and `duration` 0 are not on the page.

## 10. Decisions and open questions

- **DEC1:** The toast layer is the tenant, not an inline node.
- **DEC2:** Declarative `<Overlay>` with an app-owned flag; no imperative service in V1.
- **DEC3:** `duration` is seconds, 0 or less means sticky.
- **DEC4:** The action does not dismiss (an "Undo" must survive long enough to be used).
- **DEC5:** The timer is a stylesheet animation, so it uses the animation runtime's clock and its
  pause state instead of a timer hook the behavior seam does not have (`Instance::tick` has no caller).
- **Open:** a queue owner; whether `danger` should be assertive; reduced-motion behavior for a sticky toast.
