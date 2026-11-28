# Overlay lowering decision (ADR-081 Proposed) and OverlayBinding

## What changed
- `docs/design/overlay-lowering.md` and `decisions/ADR-081-declarative-overlay-element.md` (Proposed): TSX opens an overlay through a declarative `<Overlay open anchor ...>` element whose children are the owning component's own subtree (no component-as-value, no second instance); controlled by `open`, with `onDismiss`; the anchor is a `ref`; library components own their trigger. Pointers added in the overlays spec, v1-widget-set section 6, decisions and docs indexes.
- `OverlayBinding` (`include/tessera/ui/overlay/overlay_binding.hpp`, `src/ui/scene/overlay_binding.cpp`): the engine side. Acts on edges of the `open` prop, builds the owner's content, resolves the anchor node, reports host dismissals to the owner, closes on destruction. Public-api baseline updated (additive).

## Verification
- ctest `overlay_binding` (4 cases, Windows Release); `python -B scripts/gates.py --quiet` 15/15; clang-format 22.1.3 on changed C++.
- Not run on Linux (no platform-specific code).

## What is left
Owner: accept or change ADR-081. Then the compiler slice (IR node, analyzer, codegen, preview) and Popover, Dialog, Select, Tooltip, Toast, Menu. #1059 and #1048 narrowed by comment.

Refs #1048, #1059 (neither closed)
