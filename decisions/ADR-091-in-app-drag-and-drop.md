# ADR-091: In-app drag and drop is Tessera-native; the OS is used only at the edge

- Status: Accepted
- Date: 2026-12-05
- Area: runtime
- Issues: #1312, #1319, #1320, #1324, #1328
- Evidence: Accepted drag-and-drop contract; [scroll-and-gestures-v1.md](../docs/specs/scroll-and-gestures-v1.md) section 5 and the platform-shell spec define it; the in-app drag layer and gesture props remain to be built (issue #1328).
- Related: [ADR-090](ADR-090-no-imperative-animation-apis.md), [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md),
  [ADR-019](ADR-019-power-aware-runtime.md), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md),
  [platform-shell-v1.md](../docs/specs/platform-shell-v1.md) section 3,
  [scroll-and-gestures-v1.md](../docs/specs/scroll-and-gestures-v1.md) section 5,
  [interaction-defaults-v1.md](../docs/specs/interaction-defaults-v1.md),
  [accessibility-v1.md](../docs/specs/accessibility-v1.md); issues #1324 (this decision), #1328
  (gesture props), #1319 (presence), #1320 (layout animation, FLIP), #1312 (goldens).
- Terms: a **drag session** is the interval from a lift (threshold crossed, long-press on touch, or
  the keyboard lift) to a drop or a cancel. The **drag layer** is a node on the overlay layer that
  shows the dragged item and follows the pointer. A **drop target** is a node that declares what it
  accepts. **OS drag** is the platform's own drag and drop through the platform shell.

## Context

`onDrag*` is "not defined in V1" only because the gesture recognizers name no handler props (Q21).
Apps such as a Kanban board and a sortable list need drag and drop, and the component library
already lists `Sortable` (stage 3) and `Kanban` (stage 5). The pieces exist: pointer capture, a
gesture arena that arbitrates scroll, drag, selection and capture, `long_press_ms`, the overlay
layer, and an OS drag specification in the platform shell (external files, file promises).

## Decision

1. **In-app drag runs inside the engine** on pointer capture and the gesture arena, with the drag
   layer on the overlay layer and drop targets found by scene hit testing that respects
   `pointer-events`. It does not use HTML5 `dataTransfer` or the `dragover` + `preventDefault`
   protocol.
2. **OS drag is used only** for files and text entering or leaving the app, and for a drag between
   windows. A drag that starts in the app and leaves the window hands off to the platform shell; a
   drop that returns is an ordinary session again. The two paths share the payload type of the
   platform shell, so a drop target does not care which path delivered the payload.
3. **API shape** (names are decided in the spec slice, not here): behavior hooks in the style of
   [behavior-hooks-v1.md](../docs/specs/behavior-hooks-v1.md), `useDraggable` and `useDropTarget`,
   with typed events (start, over, leave, drop, end, cancel) that carry an id, the payload and the
   node-local position. A `draggable` attribute on `View` may be sugar for the hook.
4. **Every session has**: a drag threshold from the interaction defaults, cancel on Escape, pointer
   cancel and window blur, edge autoscroll of the nearest scroll ancestor on the fixed-step clock
   with a bounded step, a drop outcome chosen by the target (the source never assumes a move), and a
   confirmation for destructive moves.
5. **Keyboard and accessibility are part of the feature, not a follow-up**: Space lifts a focused
   item, arrows move between drop targets, Space drops, Escape cancels, and each step is announced
   through an `aria-live` region. A component that offers drag without this path fails its own
   acceptance test.
6. **Touch** lifts by long-press and must not fight scrolling or the selection handles; the arena
   decides.
7. **Motion**: neighbors make room and settle with FLIP ([#1320](https://github.com/thnak/Tessera/issues/1320)); reduced motion skips the animation and keeps the result.
8. **Cost and idle**: a session wakes the loop and nothing else; after a drop or cancel the app
   returns to zero presents. Damage is the dragged image plus the slots that changed. A virtualized
   list ([ADR-087](ADR-087-dormant-subtrees-and-windowing.md)) keeps an off-screen drop slot
   addressable.

## Consequences

- One behavior on every platform, testable on the `ManualClock` with lavapipe goldens (#1312).
- The engine owns hit testing, autoscroll and the drag image; that is real work, listed in the
  slices of #1324.
- A drag out to another application is possible only through the platform shell path and is as
  capable as the platform makes it (Android and iOS are "limited" in platform-shell-v1 section 1).

## Alternatives

- **OS drag and drop for everything.** Rejected: behavior differs per OS, it is not deterministic in
  tests, an OS drag session can take over the input loop, the drag image is not ours to animate, and
  a keyboard path is not offered by the platforms.
- **Two unrelated APIs** (in-app hooks and a separate file-drop API). Rejected: a card dragged out of
  the window and back would be two features; the shared payload type of decision 2 avoids it.

## Follow-up

Slices of #1324: runtime session state machine; `Sortable` and then `Kanban` as the acceptance scene;
TSX hooks, IR and codegen; external file drop through `shell_*`; goldens, accessibility tests and a
guibench scene.
