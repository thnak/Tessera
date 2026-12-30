# In-app drag and drop v1

Status: implemented (engine, `useDraggable`, `useDropTarget`; issue #1324; files from the operating
system, issue #1905)
Decision: [ADR-091](../../decisions/ADR-091-in-app-drag-and-drop.md)
Related: [behavior-hooks-v1.md](behavior-hooks-v1.md),
[scroll-and-gestures-v1.md](scroll-and-gestures-v1.md), [accessibility-v1.md](accessibility-v1.md)

## 1. Hooks

```tsx
const card = useRef<View>(null);
const drag = useDraggable(card, {
  id: "card-1",            // required: what the drop target receives
  group: "cards",          // default "default"
  disabled: false,
  onDragStart: (id) => ...,
  onDragEnd: (id, dropped) => ...,   // dropped: a target took it
});
const column = useRef<View>(null);
const drop = useDropTarget(column, {
  group: "cards",
  disabled: false,
  onDrop: (id, x, y) => ...,         // x, y: the point in the target's box, logical px
  // Files from the operating system (section 9).
  accept: "png,jpg",
  onFile: (path, name, index, count) => ...,
  onFilesRejected: (count) => ...,
  onFileEnter: () => ...,
  onFileLeave: () => ...,
});
// drag.dragging, drop.over
```

A target accepts only sources of its own group. A node may be both a source and a target (a sortable
row). A source is made focusable while its hook is attached. The source never assumes a move: the
target's `onDrop` changes the data, and `onDragEnd` reports whether a target took the item.
Callbacks follow [behavior-hooks-v1.md](behavior-hooks-v1.md) section 4; the source's `onDragEnd`
runs before the target's `onDrop`, because a drop handler may move and remount the source.

## 2. Lift

| Input | Lifts when |
| --- | --- |
| Mouse, pen | The left button moves 8 logical px from the press |
| Touch | A long press; a finger that moves first scrolls as usual |
| Keyboard | Space on the focused source |

A press on a text field or a slider inside a source belongs to that control. A press on a source
starts no static text selection. When the drag lifts, the content under the press receives
`PointerCancel`, so no click, `:active` or gesture pan follows.

## 3. During the drag

- The session is owned by the window's `InputRouter` and takes every pointer, key and text event
  of the drag before the content sees it. The wheel still scrolls, and the target is found again.
- The target is the nearest accepting target at or around the node hit under the pointer
  (`pointer-events` and clipping apply); the source's own subtree is skipped.
- Within 40 px of an edge of the scroll container under the pointer the container scrolls, up to
  900 px per second, with a step capped at 1/30 s. The loop ticks only while it scrolls.
- Keyboard: the arrows cycle the accepting targets in document order (and scroll them into view),
  Space or Enter drops, Escape cancels. A keyboard drop reports the target's centre.

## 4. Cancel

Escape, `PointerCancel` of the dragging pointer, and window blur or focus change cancel: the source
gets `onDragEnd(id, false)` and no target hears anything. Escape cancels the drag before it would
close an overlay. Removing the source during a drag ends the session without callbacks.

## 5. Announcements

The lift, each new target, the drop and the cancel are queued on the window's
`AnnouncementQueue` (the assertive channel), naming a node by its `aria-label`, else the source's
id. A host that supplies no queue hears nothing.

## 6. Callback ids

A session reports what happened as binding ids from `0xF0000000` up (accelerators count from 1,
window events use `0xFFFF0000`). `InputPump` adds them to `fired_accelerators()`, including those
of a long press claimed by `tick`, and the owner dispatches them like any other behavior binding.

## 7. Limits of v1

- The source itself follows the pointer through a transform and a raised `z-index` on it and its
  ancestors. There is no separate overlay drag layer yet, so a clipping ancestor (`overflow:
  hidden`, a scroll container) still clips the item outside its box.
- No motion for the neighbours that make room (FLIP, issue #1320), no confirmation step for
  destructive moves, and no windowed-list slot for an off-screen target.
- No hand-off of an in-app drag to the OS drag of another application.
- The design-time preview runs the callbacks, but a handler that rebuilds the tree ends the drag.

## 8. Verification

| Rule | Test |
| --- | --- |
| 2, 3, 4, 5, 6 | `drag_drop` |
| 1: lowering | `lowering_behaviors` |
| 1: generated code, keyed reorder by pointer and keyboard, two columns | `dnd_tsx` (`samples/drag-and-drop`) |
| 1: `dragging` and `over` re-render during a drag | `library_sortable` |
| 9: URI list, bounds, targeting, callbacks | `file_drop` |
| 9: XDND | `window_x11_file_drop` (a second connection is the drag source; needs an X server) |
| 9: `wl_data_device` | `window_wayland_file_drop` (an in-process fake compositor) |

## 9. Files from the operating system

A drag of files from a file manager, or from any application that offers them, reaches the same
drop targets as an in-app drag. A target takes files when it has `onFile` or `onFilesRejected`;
`group` does not apply, and `disabled` does. `accept` lists the extensions the target takes
(`"png,.jpg"`, ASCII case ignored); any other file is refused. The target is found as in section 3, with the same edge
autoscroll, and `over` is true while the files are over it.

| Moment | What runs |
|---|---|
| The files come over an accepting target | `onFileEnter` |
| They move to another target or leave the window | `onFileLeave` of the target left |
| They are dropped on a target | `onFile` once per kept file, in the offered order, then `onFilesRejected` once if any was refused |

A drop calls no `onFileLeave`. The callbacks carry one file each because a behavior callback carries
scalar values only: `index` runs from 0 to `count - 1`, so a handler that replaces a list starts
over at `index === 0` and appends with a functional update.

**Bounds.** A dropped path is untrusted input. A drop delivers at most 16 files; a path is at most
4096 bytes, absolute, and free of control characters; a `text/uri-list` payload over 64 KiB is
refused whole. The window driver also applies the shell module's path rule
([platform-shell-v1.md](platform-shell-v1.md) section 8), which refuses `..` components and
executable extensions. Refused files are counted, never delivered. Nothing opens or stats a dropped
file: the app gets names and paths, not sizes or contents.

**Input events.** A window backend queues `FileDragMove` (the first one enters), `FileDragLeave` and
`FileDrop`. The files of a drop travel beside the fixed-size event, in the `InputQueue`. A pointer
press or move ends a file drag whose leave was lost.

**Platforms.** A window advertises itself as a drop target only while its scene has a file target
(`hal::Window::set_file_drop_enabled`). The operating system then shows the copy cursor over the
whole window, not only over the target: a drop elsewhere does nothing.

| Backend | Mechanism |
|---|---|
| Win32 | An OLE `IDropTarget` reading `CF_HDROP`, registered on the window thread (which must not be in a multithreaded COM apartment). While registered it replaces `WM_DROPFILES` for that window, so the shell module's drop listener gets nothing |
| X11 | XDND version 5; only `text/uri-list` is read, and a payload sent in increments is refused |
| Wayland | `wl_data_device` (version 3 for actions); the data is read from the offer's pipe without blocking and given up on after 5 s. A compositor without `wl_data_device_manager` delivers nothing |
