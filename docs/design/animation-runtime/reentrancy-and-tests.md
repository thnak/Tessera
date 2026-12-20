# Animation runtime: Reentrancy, overlays, tests and deferred work

Part of the [animation runtime design](README.md). Sections 12 to 15; the heading numbers, levels and order are the original ones. Status and scope are in the
[index](README.md).

## 12. Reentrancy contract

Completion callbacks run on the tick call stack. They may call back into the same runtime, with these
guarantees:

| Callback action | Result |
|---|---|
| `clear()` | Removes finished fills and all active entries; no stale samples are returned. |
| `stop(other_id)` | Drops that entry and its sample from this tick. |
| `stop_target_name(...)` | Removes its fill and any matching active entries; no stale fill sample. |
| `restart(finished_id)` | Revives the fill at zero; this tick samples zero, not the old final value. |
| `start(same target/name)` | Supersedes the finished fill; this tick samples the new animation at zero. |
| `start(new target/name)` | Adds a new entry; this tick samples it at zero while unrelated fills remain. |

Callback order follows finished-entry order. Each callback receives the id that finished. Do not
destroy the runtime from inside a callback; use `clear()` or `stop` instead.

### Completion events (animationend / transitionend)

`AnimationInput::on_complete` runs inside `tick`. Host and app code should instead register an
`AnimationEventListener` with `add_event_listener` (remove with `remove_event_listener`). `tick`
only queues an `AnimationEvent` for each naturally finished entry (`id`, `target`, `kind`,
`name`, `property`, `elapsed`); nothing is invoked from the tick loop's mutation.
`FramePipeline::tick` calls `dispatch_events()` after style/dirty collection, and requests a frame
when a listener left animations running.

- `name` is the `@keyframes` name for `AnimationKind::Animation` and the property for
  `AnimationKind::Transition` (set by `start_transition*`); `elapsed` is the active time
  (`duration * iterations`, delay excluded, the reduced-motion clamped value when clamped) for an
  end event, the active time reached for a cancel, the iteration boundary for an iteration.
- `AnimationEvent::phase` is one of `Run` (transitions only, at `start`), `Start` (delay elapsed),
  `Iteration`, `End`, `Cancel`. A paused or frozen entry reports nothing until it advances.
- Events are queued, at most `kMaxPendingAnimationEvents` (256) at a time, in a reserved buffer;
  the newest beyond it are dropped and counted (`dropped_events()`). The events of one `tick` are
  sorted by the time they happened, ties by entry id. `stop*`, `restart*` and supersession (same
  target/property transition, same name animation) of an unfinished entry queue a `Cancel`;
  `clear()` is a reset and queues nothing; a finished fill removed later is silent. An event
  already queued by a finished entry still dispatches.
- Reduced motion clamps timing at start (zero delay, one iteration), so a clamped animation still
  fires `Start` and `End`, and no `Iteration`.
- Dispatch swaps the queue with a second reserved buffer and snapshots the listeners, so a listener
  may start, stop or restart animations and add/remove listeners; a listener removed earlier in the
  same dispatch is skipped; a nested `dispatch_events()` is a no-op. `FramePipeline::tick` then
  hands each event to the scene (bubbling) through the hook overload. New animations are ticked next
  frame. The TSX surface is
  [`common-and-events.md`](../../specs/jsx-intrinsics-v1/common-and-events.md) section 5 (#1318).

## 13. Overlay and dirty domains

`apply_animation_result(style, result, target)` applies samples for one target. Later declarations
for the same property win. `collect_animation_declarations(result)` groups declarations by target.
`dirty_for_declarations` maps properties to `Dirty` bits:

- opacity/color-ish properties (including `border-*-color`) -> paint/render; `opacity` is the one
  property whose effect composites the whole subtree, so the frame pipeline additionally marks the
  target's descendants (`declarations_dirty_paint_subtree`, paint-pass.md section 14.1);
- layout-affecting properties -> layout/paint/render;
- transform-only effects -> paint/render.

The tick result already contains the union of dirty domains from the post-callback samples.

## 14. Tests

| Executable | Coverage |
|---|---|
| `animation_runtime` | start/tick/finish, callbacks, stop/clear, wake, dirty |
| `animation_fill` | retained finals, no wake/repeat callback, supersession, cleanup |
| `animation_pause` / `animation_pause_name` | held samples, no wake, idempotent target/name counts |
| `animation_stop` / `animation_stop_name` | target/name removal, paused entries, no callbacks |
| `animation_restart` / `animation_restart_id` | active reset, fill revival, callback repeat, isolation |
| `animation_state` | active/settled counts by target/name |
| `animation_play_state` | computed-style pause/resume of active names |
| `animation_ensure` | idempotent style starts, fill skip, play state |
| `animation_sync` | add/remove reconciliation, `none`, invalid no-op |
| `animation_loop` | frame requests for active/finishing work, sleep for paused/fill/idle |
| `animation_callback` | callbacks see fills, clear/stop wins, same-name/property supersedes |
| `animation_tick_reentrancy` | post-callback samples and dirty domains |
| `animation_event` | queued/dispatched end events, stop/supersede never end, reduced motion, reentrant listeners |
| `animation_lifecycle` | run/start/iteration/end/cancel phases, elapsed values, ordering inside one tick, the 256 bound |
| `animation_scene_events` | bubbling scene delivery from `FramePipeline`, payload seconds, drop counter |
| `animation_reduced_motion` | opacity clamp, instant non-opacity, spring snap |
| `animation_pipeline` | parse -> lookup -> start -> tick -> overlay |
| `animation_style` | longhands, shorthand fallback, paused starts, invalid input |
| `starting_style` | `@starting-style` prepare/cascade/blob/static and entry transitions through `FramePipeline` |
| `frame_pipeline` | animation -> target dirty, needs-style/layout, damage/redraw plan, full-redraw normalization, idle skip |

## 15. Deferred

- `display`/`visibility` exit transitions, `calc-size()` arithmetic and `offset-path` (section 17).
  `@starting-style` entry transitions and `interpolate-size` ship, and colour interpolation between
  keyframes follows CSS Color 4 section 12.
- `animation-composition` across iterations and for lists other than `transform`, numbers, lengths
  and colours (section 17).
- `view()` phases, named timelines/`timeline-scope`, and per-ancestor scrollers beyond the
  section 18 root-scroller subset (issue #1721).
- View transitions and shared elements.
- Declarative `useAnimatedValue` code generation.
- Runtime policy changes that retroactively clamp already-running animations.
- Cross-target shared-element coordination.
