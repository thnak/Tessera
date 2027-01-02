# Common attributes, event payloads and handler rules

Part of [`jsx-intrinsics-v1`](README.md). Notation: see section 2 of the README.

## 1. Common and reserved attributes

Accepted on every intrinsic unless the "Not on" column says otherwise. The set of reserved names is
that of subset spec 10.2 and [`component-model-v1.md`](../component-model-v1.md) section 3.

| Attribute | Type | Value | Default | IR | Not on | Rules |
|---|---|---|---|---|---|---|
| `key` | string or int | E | - | `key` | none | Required on the root element of a `.map` callback; elsewhere rejected (subset 10.2). `key` on a list template that is a `Component` node is the same rule. Not `bool`, not `float`. React's use of `key` to force a remount outside lists is not supported ([`react-compat.md`](react-compat.md) section 4) |
| `ref` | name of a `useRef<T>` | name | - | `refs[]` | `Spacer`, `ErrorBoundary` | `T` must equal the element type column of README section 3 (for aliases: the table of `html-aliases.md` section 4). Callback refs (`ref={fn}`) and object refs not from `useRef` are rejected (`TESSERA_JSX_SUBSET_FUNCTION_VALUE`). The members of a ref are not specified in V1 [Q6]; in V1 a ref is used only by developer C++ in native handlers and effects |
| `className` | string | E | - | `props.className` | `Spacer`, `ErrorBoundary` | Space-separated class names, checked against the project stylesheets (unknown class is a warning, subset 10.3). `class` is not accepted ([`react-compat.md`](react-compat.md) section 4) |
| `style` | object literal | L (keys), E (values) | - | `style` | `Spacer`, `ErrorBoundary` | Subset 10.3. A `style` object that is not an inline literal is `TESSERA_JSX_SUBSET_STYLE_DYNAMIC` |
| `id` | string | L | - | `props.id` | `Spacer`, `ErrorBoundary` | Selector target (`#id`) and nothing else in V1: it is not a label target and not an automation id [Q7]. Duplicate literals in one component are a warning |
| `role` | enum literal | E | per element | `props.role` | `Spacer`, `ErrorBoundary` | One of the tokens of the table in section 1.1. An expression is applied at run time as dynamic role metadata (a component forwards a prop into it, Item's `as`); a value outside the tokens is not rejected at lowering (the library writes landmark tokens such as `banner` and `toolbar`) and degrades to the generic role in the accessibility tree |
| `aria-label` | string | E | - | `props["aria-label"]` | `Spacer`, `ErrorBoundary` | The accessible name; overrides a derived name |
| `aria-hidden` | bool | E | `false` | `props["aria-hidden"]` | `Spacer`, `ErrorBoundary` | Leaves the node and its subtree out of the accessibility tree |
| `tag` | string | L | `""` | `props.tag` | same | The tag an alias was written as; aliases inject it and a type selector (`h1 { }`) matches it ([`html-aliases.md`](html-aliases.md) rule 9) |
| `aria-start` | string | E | `""` | `props["aria-start"]` | same | First number of an ordered list; `ol start` is rewritten to it (a static integer) ([`list-style.md`](../../design/list-style.md)) |
| `aria-reversed` | bool | E | `false` | `props["aria-reversed"]` | same | An ordered list counts down; `ol reversed` is rewritten to it |
| `aria-value` | string | E | `""` | `props["aria-value"]` | same | The number of a list item; `li value` is rewritten to it (a static integer) |
| `aria-colspan` | string | E | `""` | `props["aria-colspan"]` | same | Columns a table cell or `col` spans; `td`/`th` `colSpan` and `col` `span` are rewritten to it (a static integer) ([`table-layout.md`](../../design/table-layout.md)) |
| `aria-rowspan` | string | E | `""` | `props["aria-rowspan"]` | same | Rows a table cell spans (0 to the end of the group); `td`/`th` `rowSpan` is rewritten to it |
| `aria-href` | string | E | `""` | `props["aria-href"]` | same | Where a link goes; `a href` is rewritten to it (a static string of at most 2048 bytes, [`html-aliases.md`](html-aliases.md) section 3.5) |
| `aria-for` | string | E | `""` | `props["aria-for"]` | same | The `id` of the control a label belongs to; `label htmlFor` is rewritten to it (a string or an expression) |
| `aria-current` | string | E | `""` | `props["aria-current"]` | same | The current item of a set (`"page"`, `"step"`, `"location"`, `"date"`, `"time"`, `"true"`); `"false"` and empty are not current. The accessibility tree sets `State::Current` ([`accessibility-v1.md`](../accessibility-v1.md) section 2); a `NavLink` emits `"page"` or `"false"` unless the author wrote one |
| `aria-level` | string | E | `""` | `props["aria-level"]` | same | Heading level `"1"`-`"6"` (`h1`-`h6` inject it and the user-agent sheet sizes by it), or the depth of a `treegrid` row; assistive technology gets it as the level ([`ua-audit.md`](../../reference/ua-audit.md)) |
| `aria-disabled`, `aria-selected`, `aria-expanded`, `aria-busy`, `aria-invalid`, `aria-readonly`, `aria-required` | bool | E | `false` | `props["aria-..."]` | same | The state of the same name in [`accessibility-v1.md`](../accessibility-v1.md) section 2 |
| `aria-haspopup` | `"false"`, `"true"`, `"menu"`, `"listbox"`, `"tree"`, `"grid"`, `"dialog"` | E | `"false"` | `props["aria-haspopup"]` | same | The control opens a popup of that kind; the accessibility tree sets `State::HasPopup` for anything but `"false"`/empty ([`accessibility-v1.md`](../accessibility-v1.md) section 2). ADR-100 |
| `aria-checked` | `"true"`, `"false"`, `"mixed"` | E | - | `props["aria-checked"]` | same | `checked/mixed` state |
| `aria-pressed`, `aria-modal` | bool | E | `false` | `props["aria-..."]` | same | A toggle button's pressed state; a modal dialog's content (the overlay host sets `aria-modal` for a modal layer) |
| `aria-live` | `"off"`, `"polite"`, `"assertive"` | E | `"off"` | `props["aria-live"]` | same | How a change in this region is announced (a Toast is `polite`, an Alert `assertive`; [`accessibility-v1.md`](../accessibility-v1.md)) |
| `aria-orientation` | `"horizontal"`, `"vertical"` | E | - | `props["aria-orientation"]` | same | Orientation of a `tablist`, toolbar or separator (vertical Tabs, #1077) |
| `aria-sort` | `"ascending"`, `"descending"`, `"none"`, `"other"` | E | - | `props["aria-sort"]` | same | The sort state of a `columnheader` (a `DataGridHeadCell` sets it on the sorted column; the accessibility tree does not map it yet, [`DataGrid.md`](../components/DataGrid.md) section 5). ADR-109 |
| `aria-multiselectable` | bool | E | `false` | `props["aria-multiselectable"]` | same | The rows of this table or list can be selected more than one at a time. ADR-109 |
| `aria-rowcount`, `aria-colcount` | int | E | - | `props["aria-..."]` | same | The row count (header included) and column count of the whole table when only part of it is realized (a virtualized grid). ADR-109 |
| `aria-rowindex`, `aria-colindex` | int | E | - | `props["aria-..."]` | same | The 1-based position of a row in the whole result (header = 1) and of a cell in its row. ADR-109 |
| `aria-valuenow`, `aria-valuemin`, `aria-valuemax` | int | E | - | `props["aria-..."]` | same | Slider value and bounds (issue #236); the accessibility tree reads `aria-valuenow` as the value ([`accessibility-v1.md`](../accessibility-v1.md) section 2) |
| `automationId` | string literal, decimal uint64 | L | - | `automationId` | none | Must equal the computed `uiId` (ir-v1 section 3.1); a mismatch is a validator error |
| `part` | string | L | - | `props.part` | `Spacer`, `ErrorBoundary` | Space-separated part names that expose the element to its component host; targeted by `::part()` ([`stylesheet-v1.md`](../stylesheet-v1.md) section 6.3, ADR-047 item 3). Static: a non-literal value is `TESSERA_IR_UNSUPPORTED` |

Any other `aria-*` name is `TESSERA_JSX_SUBSET_UNKNOWN_PROP` in V1 (the V1 set is closed so that every
accepted name has a defined effect; `aria-labelledby`, `aria-describedby`, `aria-controls` need an id
relation that no spec defines [Q7]). `data-*`, `title`, `hidden`, `accessKey`,
`contentEditable`, `draggable`, `dangerouslySetInnerHTML` are rejected (subset 10.2 and
[`react-compat.md`](react-compat.md) section 4).

### 1.1 Role tokens

Roles are written as WAI-ARIA tokens, because React code already uses them. They map to the roles of
[`accessibility-v1.md`](../accessibility-v1.md) section 2.

| Token | Accessibility role | Token | Accessibility role |
|---|---|---|---|
| `generic`, `presentation`, `none` | generic (the last two also hide the role) | `switch` | switch |
| `button` | button | `slider` | slider |
| `link` | link | `progressbar` | progress |
| `heading` | heading | `list` | list |
| `img` | image | `listitem` | list item |
| `textbox` | text field | `tab` | tab |
| `checkbox` | checkbox | `tabpanel` | tab panel |
| `radio` | radio | `dialog`, `alertdialog`, `menu`, `menuitem`, `tooltip`, `alert`, `paragraph` | same name |
| `table`, `row`, `cell`, `columnheader`, `rowheader`, `rowgroup` | same name | `tablist` | tab list |
| `group`, `radiogroup` | group | `listbox`, `option` | list box, option |
| `status` | status | `grid`, `gridcell` | table, cell (the ARIA grid is a table whose cells take focus, [ADR-109](../../../decisions/ADR-109-data-grid.md)) |
| `meter` | meter | `treegrid` | tree grid: a table of rows with `aria-level` (UIA DataGrid, AT-SPI tree table) |
| | | `menubar` | menu bar |

`text` and `scroll view` have no token: they are the implied roles of `Text` and `Scroll`. Each
intrinsic has an implied role (`Button` is `button`, `TextInput`/`TextArea` are `textbox`, `Image`
is `img`, `Text` is `text`, `Scroll` is `scroll view`, others `generic`); an explicit `role` replaces
it. The exact vocabulary belongs to the accessibility spec; this table is the compile-time list [Q7].

## 2. Event payload records

Each event passes one payload. These are record types ([`jsx-subset-v1.md`](../jsx-subset-v1.md)
section 8.2: member access is allowed on a record whose type is known). They are declared once in the
framework typings (`.d.ts`, subset 16.2) and in the table of [`machine-readable.md`](machine-readable.md).
The field lists are the proposal of this spec; the normative event model is
[`input.md`](../../design/input.md) section 3, which does not yet list per-event fields [Q2].

| Record | Fields (all required) | Used by |
|---|---|---|
| `PointerEvent` | `x: float`, `y: float` (logical px in the box space of the node the handler is written on: `(0, 0)` is its top-left corner, so a captured drag can read below 0 or past the width, section 3.1), `width: float`, `height: float` (the border-box extent of that same node from the last layout, issue #1729: `e.x / e.width` is a 0..1 fraction, `0` before any layout), `pointerId: int`, `pointerType: "mouse" \| "touch" \| "pen"`, `button: int` (0 left, 1 middle, 2 right, 3 back, 4 forward, 5 other), `shift: bool`, `ctrl: bool`, `alt: bool`, `meta: bool`, `rtl: bool` (the computed `direction` of the handler's node is `rtl`) | `onPointerDown/Up/Move/Enter/Leave/Cancel` |
| `ClickEvent` | the fields of `PointerEvent`, but `pointerType` also allows `"keyboard"` and `"assistive"`; for those, `x`,`y` are the node center (`width / 2`, `height / 2`) and `button` is `0` | `onClick` |
| `KeyEvent` | `key: string` (W3C key value: `"Enter"`, `"Escape"`, `"a"`, `"Alt"`, `"F1"` to `"F12"`), `code: string`, `repeat: bool`, `shift`, `ctrl`, `alt`, `meta: bool`, `rtl: bool` (as on `PointerEvent`; `key` is the physical key, so a mirrored control swaps Left and Right itself), and `target`, `currentTarget`, which can only be compared with each other (`e.target === e.currentTarget`: the handler's node itself holds focus) | `onKeyDown`, `onKeyUp` and their `on...Capture` forms |
| `FocusEvent` | no fields | `onFocus`, `onBlur` |
| `TextChangeEvent` | `value: string`, `target: TextTarget` | `onChange` |
| `TextSubmitEvent` | `value: string`, `target: TextTarget` | `onSubmit` of `TextInput`/`TextArea` |
| `TextTarget` | `value: string` | member `target` of the two records above |
| `TextSelection` | `anchor: int`, `focus: int` (grapheme offsets, [`text-editing-v1.md`](../text-editing-v1.md) section 2; affinity is not exposed) | `onSelectionChange` and the `selection` prop |
| `CompositionEvent` | `text: string`, `start: int`, `end: int` | `onCompositionStart/Update/End` |
| `ScrollEvent` | `offsetX: float`, `offsetY: float`, `viewportWidth: float`, `viewportHeight: float`, `contentWidth: float`, `contentHeight: float` | `onScroll` |
| `ClickEvent` | the click record, also the `onDoubleClick` payload | `onClick`, `onDoubleClick` |
| `ContextMenuEvent` | `x: float`, `y: float` (logical px in the box space of the node the handler is written on, like `PointerEvent`; for a keyboard request it is the handler node's centre), `width: float`, `height: float` (the handler node's border-box extent, issue #1729, like `PointerEvent`), `keyboard: bool` (`true` for Shift+F10 / Menu key) | `onContextMenu` |
| `WheelEvent` | `deltaX: float`, `deltaY: float` (platform wheel units with the web sign, so a positive `deltaY` scrolls content down; one notch is one unit on every platform), `shift: bool`, `ctrl: bool`, `alt: bool`, `meta: bool` | `onWheel` |
| `GestureEvent` | `phase: "began" \| "changed" \| "ended" \| "canceled"`, `x: float`, `y: float` (node-local logical px, like `PointerEvent`), `velocityX: float`, `velocityY: float` (logical px/s), `scale: float` (pinch), `rotation: float` (radians), `pointerKind: "mouse" \| "touch" \| "pen"` | `onTap`, `onDoubleTap`, `onDrag`, `onSwipe`, `onPinch`, `onRotate` and their `on...Capture` forms (issue #1861, [`scroll-and-gestures-v1.md`](../scroll-and-gestures-v1.md) section 5.3) |
| `SizeChangeEvent` | `width: float`, `height: float`, `contentWidth: float`, `contentHeight: float` (logical px; border box and content box, [layout observation](../../design/layout-observation.md) section 6.1) | `onSizeChange` |
| `AnimationEvent` | `animationName: string` (the `@keyframes` name), `elapsedTime: float` (seconds, section 5) | `onAnimationStart/Iteration/End/Cancel` |
| `TransitionEvent` | `propertyName: string` (the CSS property, kebab-case), `elapsedTime: float` (seconds, section 5) | `onTransitionRun/Start/End/Cancel` |
| `ErrorInfo` | `code: string`, `message: string` | `onError` of `ErrorBoundary` ([`error-model-v1.md`](../error-model-v1.md) `Error`, reduced to the two fields that are safe to show) |
| `MediaEvent` | `position`, `duration`, `buffered`, `seekableStart`, `seekableEnd`, `liveLatency`, `rate`, `volume`: double; `width`, `height`: int; `isLive`, `playing`, `buffering`, `stalled`, `muted`: bool; `quality`, `variant`, `audioTrack`, `code`, `message`: string | every `Video`/`AudioPlayer` event except `onEnded`; each fills the fields named in [`media-components-v1.md`](../media-components-v1.md) section 4 |

`value` and `target.value` of `TextChangeEvent` are always equal; `value` is the Tessera form and
`target.value` the React form ([`react-compat.md`](react-compat.md) section 2, [Q1]). A payload
of a secure field carries the real text to the handler (the handler is the app's own code); the
redaction rules of [`text-editing-v1.md`](../text-editing-v1.md) section 10 apply to logs and snapshots.
A record of this table is also a callback-prop parameter type (#1728,
[`component-model-v1.md`](../component-model-v1.md) section 3): the same record crosses a component
boundary unchanged, so its readable fields are the handler's (`e.x`, `e.pointerId`, `e.button`,
`e.ctrl`, ... for a pointer record).

## 3. Handler rules for events

1. A handler is one of the three forms of subset spec section 9 and nothing else.
2. A handler may declare fewer parameters than the payload, never more than one: `onClick={() => ...}`
   and `onClick={(e) => ...}` are both accepted; `(a, b)` is `TESSERA_JSX_TYPE_MISMATCH`.
3. **Inline setter arrow** (9.2): the parameter, if present, is typed by the event row and may be
   used in arguments through member access (`e.target.value`, `e.key`). Every readable field of
   the payload records above (`e.value`, `e.x`, `e.key`, `e.anchor`, `e.pointerType`, ...) is
   exposed to every action expression of an inline handler — a setter, a service call, a store
   action or a condition — not only to a setter (#1221, #1235; the two text records share the
   `value` field). A field with no expression form yet (`KeyEvent.code`, because the scene event
   carries no physical key code) or a name that is not a field of the record is refused by
   `TESSERA_CODEGEN_UNSUPPORTED` naming the record and field, not by a generic unresolved
   reference. A scalar callback parameter (`onChange={(value: int) => ...}`, the select/slider
   shape of [`component-model-v1.md`](../component-model-v1.md) section 3) is likewise readable
   as its parameter name in every action expression of the handler. Examples that are accepted:

   ```tsx
   <TextInput value={name} onChange={(e) => setName(e.target.value)} />
   <TextInput value={name} onChange={(e) => setName(e.value)} />
   <Button onClick={() => setCount(count + 1)}>Add</Button>
   ```

4. **Setter reference** (9.1): `onChange={setName}` passes the payload's **primary member** to the
   setter. The primary member of `TextChangeEvent` and `TextSubmitEvent` is `value`; of `TextSelection`
   the whole record; for every other record there is none, and a setter reference is then accepted only
   when the state type equals the payload record type. The state type must match the primary member
   type (`string` for text events), else `TESSERA_JSX_TYPE_MISMATCH` ([Q1]; this extends 9.1,
   see [`react-compat.md`](react-compat.md) section 3).
5. **Native handler** (9.3): the first parameter, if present, is annotated with the payload record name
   imported from `"tessera"`: `(e: TextChangeEvent): void`. A different annotation (`string`) is
   `TESSERA_JSX_TYPE_MISMATCH`. `preventDefault` on the event record is the one exception to
   "records have no methods" for TSX (issue #1327): an inline handler may call
   `e.preventDefault()` on its first parameter, and the generated adapter reads the request back
   onto the scene event exactly like a stop-propagation request (ADR-100's readback pattern), so
   the default action is skipped (a context menu, Tab traversal). The preview body executes it as
   a no-op. An inline handler may likewise call `e.stopPropagation()` on its first parameter: the
   generated adapter ends the scene dispatch after the handler returns. Developer C++ may also
   set `prevent_default` natively.
6. Event delivery is on the UI thread at tick boundaries and never blocks
   ([`component-model-v1.md`](../component-model-v1.md) section 4).
7. A `disabled` element does not deliver pointer, key, focus or change events; the handler stays in IR.
   Animation and transition events are not input and are still delivered (section 5).

## 4. Events by element (summary)

The full rows are in the element tables. `P` = the six pointer events, `W` = `onWheel` (payload
`WheelEvent`, section 2), `G` = the six gesture props and the seven capture forms (section 2 and the
issue #1861 paragraph above), `K` = `onKeyDown`/`onKeyUp` and their
capture forms `onKeyDownCapture`/`onKeyUpCapture` (section 4.1),
`F` = `onFocus`/`onBlur`, `A` = the eight animation and transition events (section 5; every
element with a scene node, they bubble), `S` = `onSizeChange` (every element with a layout box; delivered
by layout observation, not through event dispatch, so it neither bubbles nor captures).

| Element | Events |
|---|---|
| `View`, `Text` | `onClick`, `onContextMenu`, `P`, `W`, `G`, `K`, `F`, `S`, `A` (`F` needs `tabIndex` on the node or a descendant; `K` needs a focused node or descendant, section 4.1) |
| `Button` | `onClick`, `onContextMenu`, `P`, `W`, `G`, `K`, `F`, `S`, `A` |
| `TextInput`, `TextArea` | `onChange`, `onSubmit`, `onContextMenu`, `K`, `F`, `onSelectionChange`, `onCompositionStart/Update/End`, `S`, `A` |
| `Scroll` | `onClick`, `onContextMenu`, `onScroll`, `P`, `W`, `G`, `S`, `A` |
| `VirtualList`, `VirtualGrid` | `onEndReached`, `onScroll`, `S`, `A` |
| `ErrorBoundary` | `onError` (no `S`, no `A`: it has no layout box and no scene node) |
| `CustomElement` | the events of its manifest entry plus `onPointer`, `onKey`, `onWheel`, `onText`, `onGamepad` as the manifest `input` list allows, and `S`, `A` |
| `Image`, `Path` | `S`, `A` |
| `Spacer` | none (no box of its own to observe; subset 11.1) |

`onWheel` is the platform wheel event, delivered through the normal capture → target → bubble path
to the deepest hit node before the scroll default action runs. A `WheelEvent` handler that wants to
own the gesture calls `e.preventDefault()` (rule 5; native C++ sets `prevent_default` directly).
`W`, like `P`, is not on `VirtualList`/`VirtualGrid` (their `onScroll` reports
the applied move) or on `Image`/`Path` (no pointer handlers). It is not on `TextInput`/`TextArea`
either: a field scrolls with its caret and has no wheel surface of its own. Evidence:
`lowering_nodes`, `codegen_generate`, `scene_event_binding`.

`onDoubleClick` (issue #1328) is on `View`, `Text`, `Button` and `Scroll` and carries a `ClickEvent`. The
InputRouter synthesizes it: the second pointer click on the same node within 500 ms and 8 px (the
router's `ClickSynthesizer::kDoubleClickSeconds`/`kDoubleClickSlop`; an input timestamp, never the wall
clock) dispatches `EventType::DoubleClick` right after that click's own `Click`, bubbling through
bindings like `onClick`. The event fires only on that second click: click streaks grow past it
(issue #1326), so a third click in the window is a triple click, not a new double. A click handler is
not delayed or suppressed, as in a browser. Evidence: `double_click`, `lowering_nodes`.
`onLongPress` (payload `LongPressEvent`) is translated by the input pump at the press point and
bubbles through bindings (issue #1328).

`onContextMenu` (issue #1327) is on `View`, `Text`, `Button`, `TextInput`, `TextArea` and
`Scroll` and carries a `ContextMenuEvent`. The InputRouter synthesizes it: a secondary-button
press dispatches it at the press point before that press's own `PointerDown` (right-button
handlers still run, matching the web); Shift+F10 or the Menu key dispatches it at the focused
node after the node's key handler, only when unconsumed, at the node's centre in scene space
(which generated bindings map into box space like any pointer event). A touch long-press claimed
by the gesture arena is translated by the input pump at the press point. It bubbles through
bindings like `onClick`. When no handler calls `preventDefault` (or sets `handled` natively),
the app host shows the default text context menu for text nodes; a handler that opens its own
menu calls `preventDefault` (the library `ContextMenu` does). Evidence: `context_menu_dispatch`,
`ref_scroll` (the ref half), `library_action_container`.

Issue #1861 settles the gesture props: `View`, `Text`, `Button` and `Scroll` take `onTap`,
`onDoubleTap`, `onDrag`, `onSwipe`, `onPinch`, `onRotate` (payload `GestureEvent`) and capture
forms `onTapCapture` through `onRotateCapture` plus `onLongPressCapture`. Capture handlers run
root -> target (target before its listener); `e.stopPropagation()` claims and `e.preventDefault()`
suppresses pan. Evidence: `lowering_gesture_events`, `codegen_gesture_props`, `gesture_scene`.

Not defined in V1, so rejected as unknown: React-only event names `onMouse*`, `onTouch*`,
`onInput`, `onKeyPress`, and `onDrag*` as a React drag-and-drop surface (drag and drop is #1324;
the gesture prop is `onDrag` and takes a `GestureEvent`, not a React `DragEvent`) [Q21].
`onEditCommand` (advanced) is deferred until `text-editing-v1.md` defines its record.

### 3.1 Reading the node's own box in a pointer handler (issues #532, #1729)

A handler never reads a layout box directly: there is no `getBoundingClientRect`, no `currentTarget`
accessor and no new IR expression. A node's geometry reaches its handler through the event payload:

- **Where the pointer is.** `x`/`y` of `PointerEvent` and `ClickEvent` are in the box space of the
  node that declared the handler (bubbled clicks included), so no origin arithmetic is needed. The
  runtime maps the scene position through the inverse of that node's world transform (the one hit
  testing uses), so scale and rotation are accounted for. A native C++ listener added with
  `Node::on_event` still sees scene coordinates; only generated bindings are mapped. A keyboard or
  assistive `ClickEvent` reports the node center, that is `(width / 2, height / 2)`.
- **How big the node is (issue #1729).** `width`/`height` on `PointerEvent`, `ClickEvent` and
  `LongPressEvent` are the border-box extent of that same node from the last layout pass, sampled
  at dispatch on the node-space copy (before any layout it is `0`, so guard the division). The
  extent is in untransformed box space -- the same space `x`/`y` are mapped into -- so a scaled or
  rotated node normalizes exactly like an unscaled one. This supersedes the `onSizeChange` state
  round trip below for in-handler reads; `onSizeChange` and `useElementSize` remain the reactive
  paths for painting. Guard with `e.width > 0 &&`, as in the example.

```tsx
const [frac, setFrac] = useState<float>(0);
<View
  onPointerDown={(e: PointerEvent) => e.width > 0 && setFrac(clamp(e.x / e.width, 0, 1))}
  onPointerMove={(e: PointerEvent) => e.width > 0 && setFrac(clamp(e.x / e.width, 0, 1))}
/>
```

The pre-#1729 form keeps working: `onSizeChange` ([`size-change-events-v1.md`](../size-change-events-v1.md))
stores `e.width` in a `float` state that starts at its initial value until the first delivery, and
the handler divides by that state. `useElementSize(ref)` (section 9 of
[`dom-substitutes-v1.md`](../dom-substitutes-v1.md)) returns the same extent reactively for a node
the handler cannot reach, but a value read in a frame is the previous pass's, so it cannot answer
synchronously inside the handler that needs it.

`onPointerDown`, `onPointerMove`, `onPointerUp` and `onPointerCancel` bubble, as in a browser: a
handler also hears the events of its descendants, with `x`, `y`, `width` and `height` of its own
node, until one calls `e.stopPropagation()`. `onPointerEnter` and `onPointerLeave` do not bubble.
Evidence: `scene_event_binding`, `gallery_slider_pointer`.

A press captures its pointer implicitly, so moves keep reaching the node outside its box (`e.x` goes
negative or past `width`; `clamp` handles it). `onPointerCancel` (issue #1704) follows the same
node-space rule: the platform-aborted contact is dispatched to the capture target before the
router releases it, so the handler learns the stroke ended abnormally. This is what unblocks
`Slider`, a splitter, a drag handle, a color-picker square and a freehand canvas. Not provided in V1: a position read outside an event, and
`hasPointerCapture`/`setPointerCapture` (capture is implicit). The extent is the node's box, not
any canvas content drawn inside it. Decision record: this composes ADR-041 (observation) and the
event contract above; issue #1729 adds the extent to the payload that already carries the position
in the same box space, so it needs no ADR.

## 4. Focusable `View`, `Text` and `Scroll` (issue #226, closes Q13)

`tabIndex` makes a `View`, `Text` or `Scroll` focusable. It is a literal or an `int` expression
(`tabIndex={i === selected ? 0 : -1}`, re-applied when it changes): `0` joins the Tab order in tree
order and `-1` is reached only by pointer or `ref.focus()` (Tab from such a node goes to the next
stop after it in tree order; the runtime contract is
[`focus.hpp`](../../../include/tessera/ui/scene/focus.hpp); a positive literal has no V1 spelling
and is `TESSERA_IR_UNSUPPORTED`). A focused `Scroll` scrolls with the arrow, Page, Home and End keys. `autoFocus` (a flag or `{true}`) asks to hold focus when the tree is
first shown and needs `tabIndex` on the same node; the first such node in tree order wins and it
never steals focus that is already held. `onKeyDown`/`onKeyUp` (`KeyEvent`, section 4.1) and
`onFocus`/`onBlur` (`FocusEvent`) are delivered while the node or a descendant holds focus.
`Focus`/`Blur` bindings bubble through ancestors like `Click` (unlike the web's non-bubbling
`focus`/`blur`; there is no separate `focusin`/`focusout` spelling), so a wrapper's
`onFocus`/`onBlur` sees a descendant's focus — the Tooltip trigger pattern.

Semantics are required, because inference is allowed only for text and labels
([`accessibility-v1.md`](../accessibility-v1.md) G-18): a node with `tabIndex` and no `role` is
`TESSERA_JSX_FOCUSABLE_NO_ROLE`, and one with no accessible name (no `aria-label` and no text
anywhere in its subtree) is `TESSERA_JSX_FOCUSABLE_NO_NAME`. Both are errors. The warning
`TESSERA_JSX_A11Y_NO_ROLE` for a node that only has an event handler is unchanged.

`r.focus()` and `r.blur()` (`r` from `useRef`, no arguments) are handler statements next to the
setter calls. They lower to the IR `focus`/`blur` actions ([`ir-v1.md`](../ir-v1.md) section 2.1) and
the generated component acts through the `FocusManager` its host passes to `set_focus_manager`
(`WindowHost::focus_manager()`); `focus` reaches a `tabIndex={-1}` node, `blur` clears focus only if
the ref holds it. The window host applies `autoFocus` once after the first frame.

`focusTrap` (a flag) makes a `View` a focus scope: while it is visible Tab stays inside it, focus
moves in when it opens, and the focus held before is restored when it hides. `focusGroup`
(`"horizontal"`, `"vertical"`, `"both"` or `"grid"`) makes a `View` a roving-focus group: its focusable
descendants are one Tab stop (re-entered on the `aria-selected` item or checked radio, else the last
active item), the arrows of the axis move among
them and wrap, and Home/End jump to the ends. In a right-to-left group Left and Right trade places. A literal string is checked at lowering; an expression
is applied at run time (dynamic metadata, like `role`) and an unknown value acts as `"both"`. `"grid"`
roves in two dimensions (ADR-109): the items are grouped into rows by the nearest ancestor with role
`row`, Left and Right move within a row, Up and Down keep the column, Home/End are the row ends,
Ctrl+Home/Ctrl+End the first and last cell, Page
Up/Down ten rows, nothing wraps, and a focused `textbox` keeps its own keys. A handler that consumes
the key keeps it. Both are `View` only, and need no role. A bad literal is `TESSERA_IR_UNSUPPORTED`;
an expression is accepted and degrades to `"both"` for an unknown value. `typeahead` (a flag, on a
`focusGroup`) moves focus to the next item whose `aria-label` starts with the typed
prefix, ignoring ASCII case: the prefix resets after one second, and a repeated character cycles
through the items that start with it.

Evidence: `focusable_view` (`tests/unit/focusable_view_tests.cpp`), `focus_scope`
(`tests/unit/focus_scope_tests.cpp`).

### 4.1 Key events

A key goes to the focused node and is delivered as in a browser: `onKeyDownCapture`/`onKeyUpCapture`
from the root to the target, then `onKeyDown`/`onKeyUp` from the target to the root. A container
therefore sees the keys of its focused descendants without a `tabIndex` of its own. A pointer press
focuses the nearest focusable node around it, so a press on the text of a button focuses the button.

- `e.stopPropagation()` ends the walk and nothing else: the default actions still run.
- `e.preventDefault()`, called by any handler on the path, skips the default actions and does not end
  the walk. A prevented key-down also types no character.
- The **default actions** run after the last handler, in this order: the editing command of a focused
  text field (Enter's submit included), the context-menu keys, Escape closing the topmost dismissible
  overlay, the click of Enter or Space, application accelerators, copy and select-all, Tab, a
  `focusGroup` move, key scrolling. F10 and a lone Alt then move focus to the menu bar ([MenuBar](../components/MenuBar.md) FR9). So an `onKeyDown` on or above a field sees the text before the
  edit, and a handler that uses the arrow or page keys inside a scroller prevents the default.
- A handler that must ignore keys of the controls inside its node tests `e.target === e.currentTarget`.

Two differences from a browser: an overlay's content bubbles through the overlay layer it is drawn in,
not through the component that opened it (clicks do the same; a React portal bubbles to its owner),
and when a handler moves focus the field that lost it does not run its editing command, where a browser
applies it to the newly focused field. The Studio preview and the interpreted tier do not run key
handlers yet (a payload record is not available there).

Evidence: `key_propagation`, `event_focus_bubble`, `payload_fields_1235`, `library_pininput_runtime`,
`gallery_catalogue_runtime`.

## 5. Animation and transition events (issue #1318)

`onAnimationStart`, `onAnimationIteration`, `onAnimationEnd`, `onAnimationCancel` (payload
`AnimationEvent`) and `onTransitionRun`, `onTransitionStart`, `onTransitionEnd`,
`onTransitionCancel` (payload `TransitionEvent`) report the life of a **stylesheet** animation
(`animation-*`) or transition (`transition-*`) on the node that carries them. They are the
declarative way to react ("remove this node after its exit animation", "move focus", "start the next
step"); there is no imperative animation API. Animations driven by `useAnimatedValue` report through
their own `onComplete` option ([`animation.md`](../../design/animation.md) section 6), never through
these props. The runtime behind them is
[`animation-runtime/`](../../design/animation-runtime/README.md) "Completion events".

**Payload.** `elapsedTime` is in **seconds** as a `float`, as on the web. `animationName` is the
`@keyframes` name as written in the stylesheet; `propertyName` is the kebab-case longhand
(`opacity`, `background-color`; a shorthand `transition: all` reports each longhand that ran). There
is no `target`/`currentTarget` field in V1: a handler on an ancestor tells the events apart by
`animationName`/`propertyName`. Neither record has methods.

**When each event fires** (the web rules, with the instant stated in animation-runtime time):

| Event | Fires | `elapsedTime` |
|---|---|---|
| `onTransitionRun` | when the transition is created, before its delay | `0`, or `-delay` when the delay is negative, capped at the duration |
| `onAnimationStart`, `onTransitionStart` | when the delay has elapsed (a zero delay: the tick that started it) | as `onTransitionRun` |
| `onAnimationIteration` | at the start of every iteration after the first; never for the last | `iteration index * duration` |
| `onAnimationEnd`, `onTransitionEnd` | when the active time ends; not for an infinite animation; not for a cancel | the active duration (`duration * iterations`, delay excluded) |
| `onAnimationCancel`, `onTransitionCancel` | an unfinished animation or transition is removed or replaced (below) | the active time reached when it was cancelled |

A zero-duration animation fires start then end in one tick. `onTransitionRun` has no animation
counterpart (the web has none either).

**Cancel (decided here; the web fires cancel in the same cases).** Cancel fires for an entry that
has not finished when (1) the `animation-name`/`transition-*` declaration is removed or changes the
named animation (a style change that no longer lists it, `animation-name: none`, `display: none`
on the node or an ancestor, which includes the program hiding it),
(2) a new transition starts on the same node and property (supersession, including a reversal), or
(3) `animation-name` re-resolves to a different `@keyframes` with the same name (a restart). A
finished animation that keeps its fill (`animation-fill-mode: forwards`) fires nothing when its
declaration is later removed. **No event fires for a node that is removed from the tree** (its
entries and its descendants' stop at the next frame): there is nothing to deliver to, and a handler that must run on removal belongs to the exit-animation pattern
(wait for `onAnimationEnd`, then remove). A cancelled entry never also fires end.

**Bubbling.** All eight bubble from the node that owns the animation to the root, like the web;
none is cancelable and there is no capture phase for generated handlers. Unlike `onSizeChange`
(section 4) they are delivered through event dispatch, so an ancestor's handler sees the events of
its descendants.

**Ordering.** Events are queued by the runtime and delivered **after the tick that produced them**,
in this order: by the animation time at which the event happened (an earlier start before a later
end), ties by the order the entries were started (for `transition: a, b` the property order of the
declaration), and for one entry run, start, iteration, then end or cancel. Several properties that
finish in the same tick therefore report in declaration order. Each event completes its whole
bubbling path before the next event is delivered.

**Delivery contract.** On the UI thread, at the tick boundary of the frame pipeline, after style,
dirty collection and animation sampling (so a handler sees the final sample of the frame it ends),
never from inside the tick's mutation: a handler that sets state, starts or cancels an animation
cannot re-enter the tick, and events it causes are delivered at the next tick boundary. The queue is
bounded (256 events waiting for a delivery) and its buffers are reserved once and swapped, not
reallocated, so queueing and delivering an event allocates nothing beyond the name copy (a name of
15 characters or fewer fits the small-string buffer; a longer `@keyframes` name costs one
allocation per event, off the dispatch path). On overflow the newest events are dropped and counted:
`AnimationRuntime::dropped_events()` and the `animation_events_dropped` perf counter (never a silent
loss). `end` and `cancel` are the events a handler most relies on, so keep the number of
simultaneous animations below the bound.

**Reduced motion** ([`animation-runtime/`](../../design/animation-runtime/README.md), reduced-motion
clamp). A clamped animation or transition is a real, very short one, so it still fires
`start`/`run` and `end` exactly as the web does for a `prefers-reduced-motion` stylesheet that
shortens the duration; `elapsedTime` is the clamped active time. Iteration events fire only for
iterations that remain after the clamp. Nothing fires for an animation the clamp removes altogether
(`animation-name: none` in the reduced-motion branch of the stylesheet).

**Handler forms** are those of section 3 (setter arrow, setter reference, native handler); a setter
reference receives the whole record, because neither record has a primary member (rule 4).
`disabled` does not suppress them. Inside a `VirtualList` item template they follow the template's
rules for events (the generated handler runs for the realized row).

**Runtime decisions.** The bubbling delivery sets `Event::text` to the name and
`Event::timestamp_s` to `elapsedTime` (the `Event` struct does not grow), through scene event types
`AnimationStart` ... `TransitionCancel`, and generated bindings run on every node of the bubble
path (not only the target, as for most events). `clear()` of the runtime is a reset and fires
nothing; `stop*` and `restart*` of an unfinished entry fire cancel; pausing (or the
adaptive-quality freeze) delays events and does not cancel. A transition has one iteration, so it
never reports iteration. The events of one step are sorted by the time they happened, ties by entry
id (start order). A node that no longer exists when its event is delivered is skipped.

Evidence: `animation_lifecycle` (runtime phases, order, cancel cases, the 256 bound, reduced
motion), `animation_scene_events` (bubbling delivery, payload seconds, a handler starting the next
step without re-entering, the drop counter), `codegen_animation_events` and
`codegen_animation_events_runtime` (generated handlers fed by the real frame pipeline),
`scene_canvas_animation_events` (the Studio preview: the motion driver's events bubble to an
ancestor's handler, which runs with the payload record; a rebuild does not restart the animation),
`lowering_animation_events` and `schema_golden` (props, payload records, typings).
