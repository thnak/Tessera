# Text editing v1: detail design

Part of [Text editing v1](../text-editing-v1.md), section 10.1. Split out to keep the main spec under
the documentation size limit; the normative rules stay in the main spec.

Ownership:

| Component | Owns | Does not own |
|---|---|---|
| `TextDocument` | UTF-8 bytes, grapheme/paragraph index, revision | Selection, focus, undo policy |
| `TextEditController` | selection, composition, undo/redo, commands | Shaping, caret geometry, native IME |
| `TextLayout` | shaped runs, caret/selection rects, bidi mapping | Text bytes/editing state |
| Input/HAL | normalized text/composition events, caret rect to platform | Editing policy, undo |
| `FormController` | value/validation/submit | Text commands/selection |

Recommended data structures:

- `TextDocument` uses a contiguous UTF-8 buffer up to 64 KiB and a piece table above it
  (G-01 below, ADR-033), plus a grapheme index. The index is versioned by `revision`.
- `TextEditController` stores `selection`, `composition`, `undo_stack`, `redo_stack`, and
  `preferred_visual_column` (for up/down movement).
- `TextLayout` caches shaped runs by `(revision, width, style, scale)`; caret/selection rects are
  derived from clusters, not bytes.

Controller state machine:

```text
Blurred -> Focused -> Editing
Focused -> Composing -> Editing (commit/cancel)
Focused -> DragSelect -> Editing
ReadOnly/Disabled: focus/select/copy only; no mutation
```

Event order per tick:

```text
platform text/composition -> input queue -> focused TextEditController
  -> document/selection/undo update -> change events
  -> layout invalidation -> paint -> accessibility snapshot
```

Rules/invariants:

- All edits go through commands; no direct document mutation from UI handlers.
- A command is atomic: text, selection, undo entry, and change descriptor commit together.
- `maxLength` counts graphemes; composition is never truncated mid-cluster. Over-limit commits
  are rejected as a whole with a diagnostic.
- External `value` changes are diffed against the current document; if composing, commit/cancel
  first. A stale controlled update is ignored by revision.
- Caret affinity is preserved across bidi runs; up/down uses visual columns, left/right uses
  logical grapheme movement.
- TextArea internal scroll is a `Scroll` container; scrolling never changes selection.
- The platform positions the native IME candidate window; the UI supplies the caret rect and
  never owns the native window.

Failure/edge cases:

- IME cancel restores the pre-composition text/selection.
- Paste over limit is rejected as a whole with a diagnostic (same rule as over-limit commits, section on `maxLength`); no truncation, so no partial cluster.
- Invalid UTF-8 is rejected at the boundary; never repair silently.
- Clipboard denied returns an error; the field remains unchanged.
- Selection outside document bounds clamps to the nearest grapheme.
- Undo during composition is ignored until commit/cancel.
- Secure fields never appear in undo persistence, snapshots, logs, or clipboard by default.

Gap-closure decisions:

- **G-01**: contiguous UTF-8 buffer up to 64 KiB; piece table above it; incremental
  grapheme/paragraph index versioned by `revision`. Undo cap 4 MiB/256 commands per field.
- **G-02**: `ui/editing` owns selection handles (44 dp); long-press selects a word; handle drag
  claims the gesture arena before scroll; platform magnifier if available, framework loupe
  fallback. Static text implemented (#1326 tail): `ui/scene`'s selection bridge publishes the two
  grab dots as a paint-only decoration (12 dp visual, 44 dp touch target) for a selection a touch
  gesture made (a mouse or pen selection, Ctrl+A and an accessibility request show none, and only a
  shown dot can be grabbed; their reach is part of the node's damage), a touch press on one
  drags only that endpoint, the input pump declines gesture-pan while it is held, a long-press
  selects the word via the double-click streak, and a drag held at a scroll ancestor's edge
  autoscrolls it at a penetration-proportional rate (see
  [interaction-defaults-v1](../interaction-defaults-v1.md) section 4). Editable-field handles and
  the magnifier/loupe remain deferred.
- **G-03**: autofill uses the platform credential/autofill service via the `autofill` hint; no
  framework password vault; secure fields never log/persist/clipboard by default.
- **G-04**: platform-local spellcheck/autocorrect only, disabled for secure/code fields; no
  network provider/custom dictionaries in V1.
- **G-05 deferred**: clipboard is text/plain only; HTML/RTF is sanitized to plain text; rich-text
  editing is out of scope.
