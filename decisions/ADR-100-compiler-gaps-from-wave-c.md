# ADR-100: Expression-language and TSX gaps that wave C hit

- Status: Implemented
- Date: 2026-12-08
- Area: compiler
- Issues: none
- Evidence: [ir.cpp](../src/compiler/ir/src/ir.cpp), the expression lowering and [lowering_async_handler_tests.cpp](../tests/unit/lowering_async_handler_tests.cpp) implement the wave C compiler gaps.
- Related: [ADR-066](ADR-066-react-core-additions-for-v1.md) (string methods), [ADR-081](ADR-081-declarative-overlay-element.md)
  (`<Overlay>`), [ir-v1-expr.md](../docs/specs/ir-v1-expr.md) section 4.2, [ir-v1.md](../docs/specs/ir-v1.md) sections 2.1
  and 3.7, [elements-other.md](../docs/specs/jsx-intrinsics-v1/elements-other.md) section 4.2,
  [react-compat.md](../docs/specs/jsx-intrinsics-v1/react-compat.md) question 3, [scene-graph.md](../docs/design/scene-graph.md) section 6
- History: **Accepted** (the owner asked for these gaps to be closed on 2026-12-08)

## Context

The overlay components of wave C (Dialog, Popover, Tooltip, Menu, Select, ComboBox) shipped with four
recorded limits, each a gap in the TSX front end and not in the engine:

1. The expression language had `startsWith` but no `includes`/`endsWith`, so a ComboBox could not narrow its
   list while the user types.
2. `e.stopPropagation()` was native-only (react-compat question 3), so a disabled menu item or a submenu row
   still closed its menu: the click bubbled to the popup's own close handler.
3. `<Overlay>` took `side`, `align`, `gap`, `dismissOnEscape`, `dismissOnOutside` and `persistent` as literals only, so
   a Dialog could not be made non-dismissible and a Popover could not take a placement.
4. `aria-haspopup` was not a prop of any element.

## Decision

1. **`includes` and `endsWith` join the total string methods.** Same shape as `startsWith`: pure, byte-wise,
   case-sensitive, the receiver is the first IR argument, the evaluator and generated C++ share one definition
   (`tessera::ui::string_includes`, `string_endsWith` in `list_ops.hpp`). `includes` leaves the rejected
   array-method list because the only form with an IR shape is the string one; an array `.includes` still has no
   total form and fails at evaluation or C++ compile time with a type error rather than silently. Case folding is
   still ASCII-only (`toLowerCase` exists since ADR-066), so a case-insensitive match is
   `a.toLowerCase().includes(b.toLowerCase())`.
2. **`stopPropagation` is one new IR action kind, `stopPropagation`**, written `e.stopPropagation()` where `e` is the
   handler's own first parameter, alone or under a guard or `if`. It has no target and no value. The handler only
   records the request in a generated member; the event adapter that called it clears the member before the call
   and ends the scene dispatch after it (a typed payload parameter no longer carries the scene event, so the
   adapter, which still holds it, does the stop). `Event::stopped` is `mutable` and `stop_propagation()` const,
   and the node-space copy a pointer binding receives hands the request back. This is the one exception to "a
   binding's event is read-only" (scene-graph.md section 6): `handled` and `prevent_default` stay read-only. A
   component with no `stopPropagation` generates the same bytes as before.
3. **`side`, `align`, `gap`, `dismissOnEscape`, `dismissOnOutside` and `persistent` of `<Overlay>` accept expressions.**
   A literal keeps its closed-token and range check; any other expression is a pure expression like `open`.
   `layer`, `focus`, `id`, `priority` and `anchor` stay literal: they are identity or structure, not state. The values are
   handed to `OverlayBinding` (`set_side`, `set_align`, `set_gap`, `set_dismiss_on_escape`, `set_dismiss_on_outside`,
   `set_persistent`) before each `update(open)`, so the entry that opens in a frame reads that frame's values; like
   `anchor`, a change while the entry is open does not reconfigure it. A `side` or `align` expression is a string
   token; one outside the closed set keeps the documented default (`overlay_side_from_token`) and never throws.
4. **`aria-haspopup` is a common prop** (`false`, `true`, `menu`, `listbox`, `tree`, `grid`, `dialog`) and the
   accessibility tree reports `State::HasPopup` for anything but `false` or empty. No platform bridge maps it yet,
   as for `State::Current`.

All four are additive: `irVersion` stays `1`. An older reader meets a new action kind only in a module that uses it.

## Consequences

- ComboBox narrows its rows by hiding the ones whose label does not contain the typed text (a class, `display: none`),
  so the reported position stays the position in `options`.
- Menu keeps its popup open on a disabled item and supports a submenu (`MenuItem submenu`), Dialog gets
  `dismissOnEscape`/`dismissOnOutside` props, Popover and Tooltip a `side`, Popover also `align` and `gap`, Menu an `align`.
- Tooltip still shows on hover only: focus events do not bubble from a descendant, and none of the four items changes
  that. It stays a recorded limit.
- A choice inside a submenu closes the submenu but not its parent: no context reaches a slot child's Menu, and a
  `stopPropagation` cannot make the parent hear a click that never reaches it.

## Alternatives

- A new IR kind for `includes` over `list<string>` was rejected: it is a different operation with a different
  type, and no component needs it.
- Passing the scene `Event` into every handler as a hidden parameter was rejected: it changes every handler
  signature for the sake of one action. A member flag costs a bool only in components that use the action.
- A `placement` prop object on `<Overlay>` was rejected: three independent props match the existing literal form
  and need no record type.

## Follow-up

- A context for `Menu` so a nested choice can close its ancestors.
- Bubbling focus events (Tooltip on keyboard focus).
