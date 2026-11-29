## Behavior callbacks: multi-value payloads, typed useHotkeys arrow, TSX end to end (#1178)

Based on origin/main `80dae36b5` (Farm 42, which carries the #1169 callback payload).

### What landed
- **Multi-parameter handlers.** `payload_params` (`emit_events.cpp`) gives a handler a C++ parameter list: one record/scalar/string as before, or up to four scalars/strings. The generated header/definition, the `bind::` dispatch thunk, the contract concept and the scaffold all take every parameter. `dispatch_behavior_accelerator` kind-checks the count and every value before calling, so a short or mismatched payload runs nothing. More than four parameters or a record among them is still a codegen error that names the callback.
- **Preview.** `run_behavior_accelerator` binds each parameter by name from the same `CallbackPayload`, and now returns true when a callback owns the fired binding.
- **Manifest.** `useHotkeys` `onTrigger` is now `(chord: string) => void` with payload `[chord: string]`; `(chord) => setLast(chord)` lowers to a typed handler.
- **Canvas route fix.** `CanvasSceneSession::key` reported `handled = false` for a chord that ran a callback, so the page would not have prevented the browser default (Ctrl+S). `PreviewSession::dispatch` now counts a callback-owning accelerator as consumed.
- **Tests.** `codegen_behavior_payload` (new): TSX -> real front end -> generated `Chords.g.hpp` -> compiled -> fired chord router -> arrow writes state. `scene_canvas_hotkey` (new): chord through the canvas session. `codegen_behaviors` (two-parameter thunk, kind checks, >4 and record refused), `lowering_behaviors` (typed arrow), `scene_behavior` (the payload test now uses real TSX instead of patched IR).
- **Docs.** behavior-hooks-v1 9.1, use-hotkeys-v1 (onTrigger row, rule 14, verification map, limits).

### Left (filed)
- #1188 record payloads (`KeyEvent`, `PointerEvent`): no record kind in `CallbackPayload`.
- #1189 the accelerator route is not wired into native windows (`InputPump` drops `accelerator_fired`, no host calls `attach_behaviors`), and the Wasm module has not been driven in a real browser.
- No shipped behavior reports more than one value yet, so the multi-value runtime path is covered by codegen text checks and compiled-code type checks, not by a behavior that fires two values.

Refs #1178, #1169, #1161

🤖 Generated with [Claude Code](https://claude.com/claude-code)
