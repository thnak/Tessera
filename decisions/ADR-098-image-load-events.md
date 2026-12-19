# ADR-098: Deferred image load events (`Image onLoad` / `onError`)

- Status: Implemented
- Date: 2026-12-08
- Area: media
- Issues: #1358
- Evidence: [image_load.cpp](../src/ui/paint/image_load.cpp), [emit_image_load.cpp](../src/compiler/codegen/src/media/emit_image_load.cpp) and [image_load_tests.cpp](../tests/unit/image_load_tests.cpp) implement deferred `Image onLoad`/`onError`.
- Related: [ADR-092](ADR-092-structured-image-sources.md) (structured image sources, the same
  `Image` payload), [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base,
  `flush_update`), [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) (dirty
  masks and `schedule_update`), [`elements-other.md`](../docs/specs/jsx-intrinsics-v1/elements-other.md)
  section 1, [`html-aliases.md`](../docs/specs/jsx-intrinsics-v1/html-aliases.md) section 3.4,
  issue #1358.

## Context

The paint sink is where an image is decoded and uploaded, so it is the only place that knows which
candidate of a source chain painted or that every candidate failed. The DOM-like contract an app
wants is `onLoad(index)` when a source loads and `onError()` when the whole chain is exhausted,
each once per resolved selection (the matching candidate chain plus the winning candidate).

The runtime half exists (issue #1299 / #1358): a node's `PaintImageStyle` carries a borrowed
`ImageLoadObserver*`; the paint pass copies it into the `ImageDraw`; `Batched2DSink::draw_image`
reports the outcome; `ImageLoadTracker` dedups the repeated per-repaint reports to one handler call
per selection and restarts when a media or DPR change selects a different source
(`include/tessera/ui/paint/image_load.hpp`). What is missing is the **host seam**: the props in the
schema, the lowering, and the codegen that turns a tracker report into a user handler call.

The hard part is threading. The observer reports **synchronously inside the paint call**. A
generated handler method ends in `apply_state()`, which mutates the scene — paint data, dynamic
children, sometimes structure. Running that mid-paint-traversal invalidates the walk the sink is
in the middle of. The report therefore cannot call the user handler directly.

## Decision

**Codegen gives each image node a tracker member; the tracker records the report and schedules an
update; the handler runs later, top of `flush_update()`.**

- Every `Image` node with an `onLoad`/`onError` binding gets a
  `std::optional<paint::ImageLoadTracker>` member, plus `image_load_pending_N_`,
  `image_load_index_N_` and `image_error_pending_N_`. `build()` `emplace()`s the tracker exactly
  once (a node never moves while mounted, so the member address is stable and the payload's
  borrowed `load_observer` pointer holds) and installs the tracker's handlers: each only stores the
  report and calls `schedule_update()`. Nothing user-visible runs inside paint.
- A generated `dispatch_image_loads()` drains the pending flags and invokes the handler — the
  typed `handler(const ImageLoadEvent&)` for `onLoad`, the no-payload `handler(const Event&)` for
  `onError` — and is called at the **top of `flush_update()`**, before `update_effects()` and
  `apply_state()`. It runs on the UI thread, outside any paint traversal, where `apply_state()` is
  the normal thing for a handler to reach. The pending flag is cleared *before* the call, so a
  handler that (indirectly) schedules another flush cannot re-enter the same report.
- The one-call-per-selection contract is the tracker's, not codegen's: `ImageLoadTracker` already
  guarantees one `onLoad(index)` per resolved selection, one `onError()` when the whole matching
  chain is exhausted, and a re-selection (media / DPR change) restarting so the old selection's
  outcome never fires. Codegen only forwards whatever the tracker emits.
- The props join the schema: `Image`'s event row gains `onLoad` (`ImageLoadEvent` payload,
  `{ index: int }`) and `onError` (no payload); `ImageLoadEvent` joins the payload type records;
  `img onLoad`/`onError` change from `HTML_ATTR` to the element's own events.

## Consequences

- The schema change is additive and `irVersion` stays `1`: a module that binds neither prop lowers
  and generates exactly the bytes it did before (`emit_image_load_declarations` /
  `emit_image_load_dispatch` emit nothing, and `flush_update()` gains no call).
- No runtime API change: the sink → observer seam is unchanged; the new record is
  `tessera::ui::ImageLoadEvent`, delivered by the generated component, never a scene `Event`.
- The generated component owns one tracker (an `std::optional`, so a component that binds nothing
  pays no storage) and four small fields per adapted node. The tracker's `std::function` handlers
  capture `this`; they are installed in `build()` and live as long as the component, matching the
  component's lifetime.
- A handler that blocks or paints is the developer's problem, exactly as for any other handler:
  it runs at the flush boundary, not inside the engine's paint.

## Alternatives considered

- **Synchronous dispatch from the observer.** Rejected: the report arrives mid-paint, and a
  generated handler ends in `apply_state()`, which mutates the scene the sink is traversing. Scene
  mutation during paint is the exact hazard the dirty-flag model exists to avoid.
- **Poll the tracker each frame.** Rejected: polling either re-reads an outcome the tracker already
  deduped (and must then re-dedup in codegen, duplicating the selection logic) or spins a
  per-frame cost for a one-shot edge. The report already exists at the moment the outcome resolves;
  recording it there is free.
- **A scene `EventType` for image load.** Rejected: the outcome comes from the paint sink, not from
  input dispatch; routing it through `bind_event` would imply an event the scene never raises and
  would run the handler from a dispatch path that also mutates mid-frame.
