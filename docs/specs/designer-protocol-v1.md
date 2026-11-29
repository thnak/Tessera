# Designer protocol v1

Status: proposed. It is not mapped to a Big Step ([AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step)); see the [glossary](../reference/glossary.md) entry "V1".
Decision record: [ADR-037](../../decisions/ADR-037-self-contained-wasm-designer.md) (self-contained Wasm designer).
Design note: [`designer.md`](../design/designer.md).

This document is the normative definition of the messages exchanged between the **host** (an editor
or the native CLI) and the **viewer** (the Wasm designer engine running in a browser page). It
defines message names, fields, ordering and error behavior. It does not define how the engine
evaluates IR ([`ir-v1.md`](ir-v1.md)), which source is accepted ([`jsx-subset-v1.md`](jsx-subset-v1.md))
or which style values are valid ([`stylesheet-v1.md`](stylesheet-v1.md)).

## 0. How to read this document

### 0.1 Terms

| Term | Meaning in this document |
|---|---|
| Host | The program that owns the project files: an editor integration, the native `tessera` CLI, or the studio page ([`designer-studio-v1.md`](designer-studio-v1.md)). It reads and writes files |
| Viewer | The static Wasm engine plus its JavaScript shell in the browser page ([ADR-037](../../decisions/ADR-037-self-contained-wasm-designer.md)). It never reads or writes project files |
| Message | One JSON object sent in one direction (section 2) |
| Request / response | A message with an `id` and the message that answers it with the same `id` |
| Event | A message that needs no answer |
| Project file | A file listed by `project.load`: a `.tsx`, `.jsx`, `.css` or token file |
| File version | A non-negative integer chosen by the host for each project file; it increases every time the host's copy of that file changes |
| NodeRef | The identity of one scene node: `componentId`, `instanceKey`, `nodeId` (section 3.2) |
| Pick mode | Viewer state in which pointer hover highlights nodes and a click selects one ([`designer.md`](../design/designer.md) section 8.1) |
| Override | A style value set in the viewer's designer override layer, not yet written to a source file ([`designer.md`](../design/designer.md) section 8.2) |
| Commit | Turning overrides into text edits the host applies (section 8) |
| TextEdit | One replacement of a byte range of a file by new text (section 3.3) |
| V1 | The first release; see the [glossary](../reference/glossary.md) |

### 0.2 References

| Reference | Subject |
|---|---|
| [`designer.md`](../design/designer.md) | Architecture, picker (8.1), style editing (8.2), hot reload (4) |
| [`ir-v1.md`](ir-v1.md) | `componentId`, `uiId`, node `id`, `source` span |
| [`automation-ids-v1.md`](automation-ids-v1.md) | Definition and encoding of `componentId` and `uiId` |
| [`jsx-subset-v1.md`](jsx-subset-v1.md) | Diagnostics format (13.1), spans (13.2), error-tolerant parsing (14) |
| [`stylesheet-v1.md`](stylesheet-v1.md) | Cascade origins (7.1), diagnostics (15), compatibility matrix (11) |
| [`devtools-protocol-v1.md`](devtools-protocol-v1.md) | The separate protocol for inspecting a running native app; not used by the designer |
| [`virtualization-v1.md`](virtualization-v1.md) | Items that exist only while scrolled into the scene |

## 1. Scope and non-goals

In scope: loading a project, sending changed source, reporting diagnostics, picking and selecting
nodes, inspecting and overriding style, and returning text edits for the host to apply.

Not in scope:

- Editing component props or children (no release scheduled, [`designer.md`](../design/designer.md) section 8.2).
- Writing files from the viewer. Only the host writes files.
- Editing developer C++ (the developer class of [ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md))
  or generated files.
- Other transports than those of section 2.1 (for example stdio). Message content is defined here;
  the two V1 transports are defined in section 2.1.

## 2. Envelope

Every message is a JSON object:

```json
{ "v": 1, "type": "source.update", "id": "17", "payload": { } }
```

| Field | Type | Required | Meaning |
|---|---|---|---|
| `v` | integer | yes | Protocol major version. This document defines `1` |
| `type` | string | yes | Message name from sections 5 and 6 |
| `id` | string | for requests and responses | Chosen by the sender of the request: a decimal string, unique among that sender's open requests. The response repeats it |
| `payload` | object | yes | Fields defined per message; `{}` if none |

Rules:

- Identifiers of the form `componentId`, `nodeId` and sizes that may exceed 2^53 are decimal
  strings, as in [`automation-ids-v1.md`](automation-ids-v1.md). Other numbers are JSON numbers.
- A receiver ignores unknown fields inside `payload`.
- A receiver answers an unknown `type` with an `error` event (code `TESSERA_DESIGNER_UNKNOWN_MESSAGE`)
  and otherwise ignores it; the session continues.
- A receiver answers a message that is not valid JSON, lacks `v`/`type`, or has a `payload` of the
  wrong shape with an `error` event (code `TESSERA_DESIGNER_MALFORMED`); the session continues.
- A message with a different major `v` is answered with `error` code `TESSERA_DESIGNER_VERSION` and
  is not processed. Minor changes in this protocol add optional fields and new message types only.
- Messages from one sender are processed in the order sent. There is no ordering guarantee between
  the two directions.
- Size and request limits are in section 2.1.

### 2.1 Transport and limits

The envelope is the same on every transport. V1 defines two:

| Transport | Use | Rules |
|---|---|---|
| WebSocket | The default: a viewer page served by the host | URL `ws://127.0.0.1:<port>/designer`, where `<port>` is `dev.preview.port` ([`project-config-v1.md`](project-config-v1.md)). One message per text frame, UTF-8 JSON. The host binds the loopback interface only and checks the `Origin` header against the origin that served the page |
| `postMessage` | A viewer embedded in an editor webview, or the studio page's in-page host ([`designer-studio-v1.md`](designer-studio-v1.md)) | One message per `postMessage` call, the envelope as a structured-clone object. The viewer accepts messages only from its parent window and only with the origin the editor gave it at start |

Limits, which both sides enforce before parsing. A violation is answered with `error` code
`TESSERA_DESIGNER_LIMIT`, and the message is not processed:

| Limit | Value |
|---|---|
| Message size | 8 MiB (8388608 bytes) of JSON text |
| One project file in `project.load` or `source.update` | 1 MiB, the same as `ui.limits.maxFileBytes` |
| Open requests per sender | 64 |
| Assets | Not sent as messages. `asset.update` lists paths; the viewer fetches each file by HTTP `GET /assets/<path>` from the origin that served it, or from the entry's `url` when present, within the limits of [`resources.md`](../design/resources.md) section 2.1 |

There is no binary encoding; all messages are JSON ([`designer.md`](../design/designer.md) section 3).
These values were chosen by the assistant as starting points. Studio services: [`studio-services-v1.md`](studio-services-v1.md).

## 3. Common types

### 3.1 SourceSpan

```json
{ "file": "ui/Counter.tsx", "offset": 120, "length": 14, "start": [8, 5], "end": [8, 19] }
```

`file` is a project-relative path with POSIX separators. `offset` and `length` are in bytes of the
UTF-8 file. `start` and `end` are `[line, column]`, both 1-based; a column counts Unicode code points
from the start of the line ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 13.2). `end` is exclusive.

### 3.2 NodeRef

```json
{ "componentId": "1234567890123456789", "instanceKey": "item-7", "nodeId": "node::2" }
```

| Field | Meaning |
|---|---|
| `componentId` | uint64 decimal string from the IR component ([`ir-v1.md`](ir-v1.md) section 2) |
| `instanceKey` | Identifies one instance among all instances of the same component. It is the `key` values of the enclosing list items, outermost first, joined with `/`; it is the empty string when the component instance is not inside any list. Defined in [`ir-v1.md`](ir-v1.md) section 3.1.1 |
| `nodeId` | The node's debug `id` string within the component ([`ir-v1.md`](ir-v1.md) section 3) |

Two NodeRefs are equal when all three fields are equal.

### 3.3 TextEdit

```json
{ "file": "ui/Counter.tsx", "offset": 120, "length": 14, "newText": "style={{ gap: 8 }}" }
```

Replace `length` bytes starting at byte `offset` of `file` by `newText` (UTF-8). `length` 0 inserts.
`offset` and `offset + length` are on UTF-8 code point boundaries.

### 3.4 Diagnostic

The diagnostic object defined in [`jsx-subset-v1.md`](jsx-subset-v1.md) section 13.1 (`code`,
`severity`, `message`, `span`, optional `suggestion`, optional related spans) with `span` encoded as
SourceSpan (3.1). Style diagnostics use the codes of [`stylesheet-v1.md`](stylesheet-v1.md) section 15.

## 4. Session lifecycle

```text
host                                   viewer
 | -- hello ----------------------------> |   (protocol versions the host supports)
 | <------------------------- ready ----- |   (chosen version, engine build id, capabilities)
 | -- project.load ----------------------> |
 | <---------------------- project.state - |   (per-component status after first parse)
 | -- source.update / ... ---------------> |
```

- `hello` payload: `{ "versions": [1] }`. `ready` payload: `{ "version": 1, "engine": "<build id>",
  "capabilities": ["pick", "style.edit"] }`. If no version matches, the viewer sends `error` with
  `TESSERA_DESIGNER_VERSION` and sends no `ready`. The `mock` capability and its messages are defined
  in [`studio-mock-services-v1.md`](studio-mock-services-v1.md) section 6; they are additive under
  `capabilities` and do not change protocol version 1.
- The viewer ignores every message except `hello` until it has answered it.
- The host sends `project.load` once per session. Loading another project requires a new session.
- The session ends when the transport closes. The viewer keeps showing its last frame and does not
  crash; the host may open a new session, which starts with `hello` again.

## 5. Messages: host to viewer

| `type` | Kind | Payload fields | Behavior |
|---|---|---|---|
| `hello` | request | `versions` | Section 4 |
| `project.load` | request | `config` (project configuration object), `files` (array of `{path, version, text}`), `assets` (array of `{path, version}`; bytes are fetched by the shell, not sent in JSON) | Replaces all viewer state; answered by `project.state` |
| `source.update` | event | `files`: array of `{path, version, text}` | Section 7 |
| `asset.update` | event | `assets`: array of `{path, version, url?}` | Font, image or theme asset changed; viewer reloads those assets and requests one frame. `url` is an opaque same-origin or `blob:` URL supplied by a host without an HTTP file origin (the studio); when absent the viewer fetches `GET /assets/<path>` |
| `viewport.set` | event | optional `width`, `height`, `dpr`, `theme` (a theme id of the project: `default` or a key of the theme asset), `colorScheme` (`"light"` or `"dark"`, the value of `prefers-color-scheme`), `reducedMotion` (boolean), `locale` (a BCP-47 tag), `direction` (`"ltr"` or `"rtl"`), `textScale` (a number > 0, the user font-scale multiplier), `safeAreas`, `foldPosture` | Sets the preview environment ([`designer.md`](../design/designer.md) section 8); omitted fields keep their value. `theme` is the value of `useTheme()` and `width` determines `useBreakpoint()` ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7.1) |
| `pick.mode` | event | `enabled` (boolean) | Section 8.1 |
| `selection.set` | request | one of: `node` (NodeRef), `source` (`{file, offset}`), `parent` (true), `none` (true) | Section 8.2; answered by `selection.set.result` |
| `style.inspect` | request | `node` (NodeRef) | Answered by `style.info` (section 9.1) |
| `style.override.set` | request | `node` (NodeRef), `property` (CSS property name), `value` (string) | Section 9.2; answered by `style.override.result` |
| `style.override.clear` | request | `node` (NodeRef) and optional `property`; without `property` clears all overrides of that node | Answered by `style.override.result` |
| `style.override.revert` | event | none | Clears every override |
| `style.commit` | request | `node`, `destination`, destination fields (section 10) | Answered by `style.commit.result` and followed by a `source.patch` event |
| `source.patch.result` | event | `patchId`, `status` (`"applied"` or `"rejected"`), optional `reason` | Host's answer to a `source.patch` (section 10.3) |
| `edit.undo` / `edit.redo` | event | none | Undo or redo the last override operation (section 9.4) |
| `platform.event` | request | `event` (a type of section 5.1), optional `args` (`{value}`), optional `timestampNs` | One normalized hardware button or environment event of a device profile; answered by `platform.event.result` (section 5.1) |
| `resource.control` | request | `action` (`fetch`, `resolve`, `fail` or `status`), `resource` (`res::<name>` or `<name>`; empty for `status`), optional `text` (the value of a string-typed resource, and the `fail` message), `number` (the value of a number-typed one), `epoch` (0 or absent: the current one) | Issue #657. Drives one **fake resource** of the open component ([`pending-ui-v1.md`](pending-ui-v1.md) section 10.4): `fetch` starts the next fetch (data is kept), `resolve` lands a completion, `fail` lands a failure that keeps the previous data, and a completion whose `epoch` is not the current one is dropped (`accepted:false`, no frame). `status` applies nothing and reports; the studio sends it after every apply, because an apply opens every resource on a fetch in flight (the Suspense fallback). Answered by `resource.control.result`; the studio's Resources panel is the sender (the mock worker of ADR-055 reaches the same export) |

### 5.1 `platform.event`

Added by the device-profile work ([`studio-device-profiles-v1.md`](studio-device-profiles-v1.md) sections 4
and 5, issue #446). The host sends **one normalized event**; the viewer feeds it to the same injector and
dispatch path the native app uses ([`os-events-v1.md`](os-events-v1.md) sections 2.3 and 3) and answers with
its effect. There is no preview-only handler: `scene_platform.cpp` is one implementation, run by the
Wasm module's `tessera_canvas_platform_event` and by the native scripted run
(`tessera_scene_preview --input-json`, steps `platform <type> [value] [@ns]`), and the input-parity gate
compares the two documents byte for byte.

Request: `event` is the wire name of the event, `args` is `{ "value": <string> }` for the events that take
one, and `timestampNs` is the **simulated** clock in nanoseconds (never a wall clock). The viewer keeps a
monotonic clock: a timestamp behind it is clamped, not refused, and an omitted one means "now".

| `event` | `value` | Normalized as | Effect in the viewer |
|---|---|---|---|
| `back` | | `BackRequested` input | Overlay, then route, else **unhandled**: the app closes (`appClosed`) and its state is discarded. The preview evaluates one component with no overlay host or route stack, so it is always unhandled there |
| `home` | | `WindowHidden`, `Suspend` | `state:"background"`; the state cells are saved (`savedState`); the tree and its state are kept |
| `resume` | | `Resume`, `WindowShown` | Hot resume from `background`: `resumed`, state kept |
| `recents` / `activate` | | `WindowDeactivated` / `WindowActivated` | `state:"inactive"` / back to `"running"` |
| `power` | | `ScreenOff` while on, `ScreenOn` while off | `state:"screenOff"`, then `resumed` on wake |
| `suspend`, `screenOff`, `screenOn` | | the event of that name | As the buttons above, without the pairing |
| `volumeUp`, `volumeDown` | | `VolumeKey` input | Dispatched to the focused node; `handled` is whether a node received it. No default action |
| `orientation` | `portrait` or `landscape` | `OrientationChanged` | The extent is swapped in place (`changed`, one layout pass, state kept) |
| `fold` | `none`, `flat`, `book`, `tabletop` | `FoldChanged` | The posture is applied in place (`changed`) |
| `theme`, `locale`, `textScale`, `ime`, `memoryPressure`, `batterySaver`, `thermal` | optional | the matching `OsEventType` | Delivered in order and recorded; `handled:false` because nothing in an evaluated preview tree reads them yet |
| `processDeath` | | none (death delivers no event) | `state:"closed"`, `appClosed`; keeps the record the last `home` saved |
| `relaunch` | | none | Only from `closed`. `relaunch:true`; the evaluation ends and the host's next apply is a cold start. `restore:true` carries the saved cells into it (death after `home`); after an unhandled `back` nothing is saved |

Result: `ok` is false with an `error` of `TESSERA_PLATFORM_UNKNOWN_EVENT` (a name this build does not know),
`TESSERA_PLATFORM_BAD_VALUE`, `TESSERA_PLATFORM_NOT_CLOSED` (a `relaunch` of a running app) or
`TESSERA_PLATFORM_NO_SESSION` (before the first apply). Otherwise `handled`, `appClosed` and `resumed` are
the effect, `state` is `running`, `inactive`, `background`, `screenOff` or `closed`, `dispatch` is `unhandled`
for a `back` and `none` otherwise, and `sequence` counts every accepted event of the session. A `closed`
app receives nothing but `relaunch`; a `back` or volume key with the screen off, or the app in the
background, is not delivered (`handled:false`). A refused event never changes the state, and none of this
ends the session ([section 12](#12-errors)).

## 6. Messages: viewer to host

| `type` | Kind | Payload fields | When sent |
|---|---|---|---|
| `ready` | response to `hello` | Section 4 | Once |
| `project.state` | response to `project.load` | `components` (array of ComponentState, section 7.3) | After the first parse of every file |
| `source.applied` | event | `files`: array of `{path, version}`, `components` (array of ComponentState) | After each `source.update` is processed (section 7.2) |
| `theme.applied` | event | `theme` (active theme id), `colorScheme` (`"light"` or `"dark"`), `chrome` (`{background, foreground, scheme}` resolved as in [`window-chrome-v1.md`](window-chrome-v1.md) section 3.3) | After `project.load` and whenever the active theme or `viewport.set` colour scheme changes; the host paints simulated system chrome from the same record the production launch artifact uses ([`designer-studio-v1.md`](designer-studio-v1.md) section 5) |
| `diagnostic` | event | `file`, `version`, `diagnostics` (array of Diagnostic) | The full diagnostic list of one file, replacing the previous list for that file at that version or older. An empty array clears the file's diagnostics |
| `error` | event | `code`, `message`, optional `ref` (`id` of the offending message) | A protocol-level or engine-level failure that is not a source diagnostic (section 12) |
| `hover.changed` | event | `node` (NodeRef or `null`), `span` (SourceSpan or `null`) | Pick mode is on and the node under the pointer changed |
| `selection.changed` | event | `node` (NodeRef or `null`), `span` (SourceSpan or `null`), `path` (array of NodeRef from the root to the node), `cause` (`"click"`, `"host"`, `"reload"`) | The selection changed (section 8.2) |
| `selection.set.result` | response | `ok` (boolean), optional `reason` | Answer to `selection.set` |
| `style.info` | response | Section 9.1 | Answer to `style.inspect` |
| `style.override.result` | response | `ok`, `diagnostics`, `overrides` (array of `{node, property, value}` after the operation) | Answer to an override request |
| `style.commit.result` | response | `ok`, optional `reason`, optional `patchId` | Section 10 |
| `source.patch` | event | `patchId`, `baseVersions` (object path → file version), `edits` (array of TextEdit) | Section 10.2 |
| `platform.event.result` | response | `ok`, optional `error`, `handled`, `appClosed`, `resumed`, `state`, `dispatch`, `sequence`, `timestampNs`, `changed`, `savedState`, `relaunch`, `restore` | Answer to `platform.event` (section 5.1) |
| `resource.control.result` | response | `ok`, `accepted`, `changed` (a frame is owed), `isPending`, `resources` (array of `{id, status, epoch, error}`; `status` is `loading`, `refreshing`, `success` or `error`), `boundaries` (array of `{id, fallback, held}`), optional `error` | Answer to `resource.control`; `ok:false` with an `error` for an unknown resource or action, or before the first apply. Nothing in it ends the session ([section 12](#12-errors)) |

## 7. Source synchronization

### 7.1 Versions

The host assigns each project file a version. `project.load` and `source.update` carry the full text
of each listed file (not a diff) and its version.

- The viewer ignores a file entry whose version is less than or equal to the version it has already
  applied for that file, and reports nothing for it.
- The host never sends two different texts with the same version for one file.

### 7.2 Processing

For each changed file the viewer runs the front end in recovery mode
([`jsx-subset-v1.md`](jsx-subset-v1.md) section 14), updates the IR of every `Valid` component, keeps
the last valid IR of every `Invalid` component, evaluates the IR diff, and requests one frame
([`designer.md`](../design/designer.md) sections 2.1 and 4). It then sends, in this order: `diagnostic`
for each changed file, then `source.applied`. If several `source.update` messages are queued, the
viewer may process them as one batch; it still sends one `source.applied` per processed batch that
lists the highest version applied per file.

A CSS file that fails to parse produces `diagnostic` events with `TESSERA_CSS_*` codes; the rules
that parsed are applied and the invalid ones are skipped, as [`stylesheet-v1.md`](stylesheet-v1.md)
section 15 specifies.

### 7.3 ComponentState

```json
{ "componentId": "1234567890123456789", "name": "Counter", "file": "ui/Counter.tsx",
  "status": "valid", "span": { "file": "ui/Counter.tsx", "offset": 0, "length": 310,
  "start": [1, 1], "end": [14, 2] } }
```

`status` is `"valid"`, `"invalid"` (the viewer shows the last valid IR for this component), or
`"never_valid"` (the component has no valid IR yet and is not rendered; its place shows an error
placeholder). `span` is the component declaration's span in the version that was processed.

## 8. Picker

### 8.1 Pick mode

- `pick.mode { "enabled": true }` starts pick mode. While it is on, the viewer sends
  `hover.changed` when the node under the pointer changes, at most once per rendered frame, and a
  click selects the node under the pointer instead of being delivered to the UI. The click is
  consumed: it does not reach any component handler.
- A click selects by modifier: no modifier selects the deepest component instance under the pointer;
  `Alt` selects the primitive node (View, Text, and so on) under the pointer; `Ctrl` (or `Cmd` on macOS)
  selects the parent component instance of the deepest one, and each further `Ctrl` or `Cmd` click on the
  same spot selects the next ancestor. The hover highlight follows the same modifiers. Ancestors and
  primitives can also be chosen with `selection.set` ([`designer.md`](../design/designer.md) section 8.1).
- While pick mode is off, the viewer routes input to the UI normally and sends no `hover.changed`.
- The node under the pointer is the deepest component instance's root-most node by default; finer
  selection uses `selection.set` with `node` or `parent` ([`designer.md`](../design/designer.md)
  section 8.1).

### 8.2 Selection

- `selection.set` with `node` selects that NodeRef; with `source` selects the deepest node whose
  source span contains the byte `offset` of `file` (this is how an editor cursor selects a node);
  with `parent` selects the parent of the current selection; with `none` clears the selection.
- If the target does not exist (stale NodeRef, offset outside any node, no current selection), the
  answer is `ok: false` with `reason` one of `"no_such_node"`, `"no_node_at_offset"`,
  `"no_selection"`, and the selection is unchanged.
- Every selection change sends `selection.changed`. `cause` is `"click"` for a pick click, `"host"`
  for `selection.set`, `"reload"` when a source update changed the selected node.
- After a source update, the viewer restores the selection by matching `(componentId, instanceKey)`
  and `nodeId`; if no node matches, it selects the nearest ancestor that does and sends
  `selection.changed` with `cause: "reload"`; if none matches, the selection becomes `null`
  ([`designer.md`](../design/designer.md) section 8.1).
- An item of a virtualized list can be selected only while it exists in the scene
  ([`virtualization-v1.md`](virtualization-v1.md)); `selection.set` for an item that does not exist
  answers `no_such_node`.

## 9. Style inspection and overrides

### 9.1 `style.info`

Response payload:

| Field | Meaning |
|---|---|
| `node` | The NodeRef inspected |
| `computed` | Object: property name → resolved value string, for every property with a non-initial value |
| `matched` | Array, highest precedence first: `{origin, selector, specificity, span, declarations}` where `origin` is `"inline"`, `"author"`, `"theme"` or `"ua"` ([`stylesheet-v1.md`](stylesheet-v1.md) section 7.1; `"theme"` marks a declaration from a token file), `specificity` is `[ids, classes, types]`, `span` is the SourceSpan of the rule (the inline `style` for `"inline"`) and `declarations` lists `{property, value, important, overridden}` |
| `box` | Layout box in logical pixels: `{x, y, width, height, margin, border, padding}` each a 4-number array top, right, bottom, left for the last three |
| `overrides` | The node's current overrides |

If the NodeRef does not exist, the response is `ok: false` with `reason: "no_such_node"` and no
other fields.

### 9.2 Setting an override

`style.override.set` applies the value in the override layer above the author and inline origins
(it wins over them for the same property, with one exception: a competing `!important` author
declaration still wins, see section 9.5, "Known deviation"). The viewer validates `property` and `value` with the
stylesheet engine, the same code the compiler uses
([`stylesheet-v1.md`](stylesheet-v1.md) section 15):

- Valid: `ok: true`; the viewer restyles only (no re-parse), requests one frame, and the override
  is marked uncommitted in the viewer UI.
- Invalid: `ok: false`; `diagnostics` holds the `TESSERA_CSS_*` diagnostic; the node's overrides
  are unchanged.

Setting an override changes only that NodeRef's node, not other instances of the same component.
Overrides are lost when the session ends and are never written without a commit.

### 9.3 Clearing

`style.override.clear` removes one override or all overrides of a node. `style.override.revert`
removes every override in the viewer.

### 9.4 Undo and redo

The viewer keeps an undo stack of override operations (`set`, `clear`, `revert`) for the session.
`edit.undo` and `edit.redo` act on it. A commit is not undoable by `edit.undo`: its effect is in
the host's files, and the host's own undo applies. After a commit the stack is cleared of the
operations the commit consumed.

"The operations the commit consumed" are exactly the committed node's: a settle removes that node's
steps from the live layer, the undo stack and the redo stack, drops any step that became a no-op, and
**keeps every other node's steps** (`OverrideLayer::consume`, asserted by
`scene_canvas_override_commit_tests.cpp`). A settle therefore does NOT clear the history as a whole, and a
page cannot derive whether Undo still has a step; the settle report carries `canUndo` and `canRedo` for
that (section 9.5). A mismatch (overrides kept) leaves the history untouched.

### 9.5 Engine mapping (issue #536)

The studio's Wasm canvas module implements sections 9.2-9.4 and the last step of 10.3 as exports
(`tools/codegen/wasm_canvas_override.cpp`); the messages above are the page's wrapping of them.

| Message | Export | Notes |
|---|---|---|
| `style.override.set` / `clear` / `revert` | `tessera_canvas_override(op, node, property, value)` | `op` is `set`, `clear`, `revert`; answers `{"overrideVersion":1,"ok","changed","canUndo","canRedo","diagnostics","overrides"}` |
| `edit.undo` / `edit.redo` | `tessera_canvas_override("undo" \| "redo", ...)` | Same report |
| commit round trip (10.3) | `tessera_canvas_settle(node)` | After `source.patch.result` `applied` and the following `source.update` has been evaluated |

- An override is applied to its one scene node as an inline declaration, so layout, paint and
  `style.info` read it through the one cascade call; it wins over the author and inline origins.
  Setting, clearing and undoing re-lay the running tree out (one pass, no evaluation), so state,
  hover and focus survive, and one frame is owed. Overrides are re-applied to every tree the session
  builds, including after a re-evaluation.
- **Known deviation: an author `!important` beats an override.** The override layer is realized as
  an inline declaration (the line above), so it takes part in the ordinary cascade, where a
  declaration marked `!important` in an author rule outranks a normal inline one. For a property
  that an author rule marks `!important`, `style.override.set` is therefore accepted (`ok: true`) but
  has no visible effect, and `style.info` keeps reporting the author declaration as the winner. The
  owner accepted this on 2026-11-19 instead of adding a dedicated cascade origin above `!important`,
  which would change the stylesheet engine's cascade for one tool. Section 9.2's "wins over them"
  is read with this exception. Revisit if designers report overrides that do nothing: the fix is a
  separate override origin in the cascade, not a change to this layer.
- Validation is the stylesheet engine's: the declaration is prepared as a one-rule sheet, so the
  diagnostics are the compiler's `TESSERA_CSS_*` codes. A declaration the scene cannot hold (longer
  than 64/256 bytes, or a node already carrying 16 inline declarations) is refused with
  `TESSERA_DESIGNER_LIMIT`.
- History is snapshots of the layer (bounded at 128), not inverse operations.
- `style.commit`'s declarations come from the layer, never from the page: `tessera_canvas_patch` takes
  no declarations argument. The `token` destination needs the theme asset staged
  (`CanvasSceneSession::set_theme_asset`). The studio page hands it over with `tessera_canvas_set_theme(file, text, theme_id)` after every apply and right before each commit (`assets.theme` path, the editor buffer, the asset's `start` theme); a project with no theme asset still answers `not_token_bound`. Since #1182 the same call also applies the asset to the running tree as `Origin::Theme` (restyle in place, no re-evaluation); the report is `{"themeVersion":1,"ok","accepted","changed","error"}`.
- `settle` compares the node's computed longhands with the overrides on against the new evaluation
  without them. Equal: the overrides leave the layer and the history. Different: they stay and the
  report carries a `TESSERA_DESIGNER_PATCH_MISMATCH` diagnostic for the page to forward. Every settle
  report also carries `canUndo` and `canRedo`: whether the override history still has a step after the
  node's own steps left it (an older module omits them and the page falls back to its own labels).

### 9.6 Page behavior (issue #585)

The studio page (`designer/web/src/lib/override-client.ts`, a plain TypeScript client with no DOM; the React
inspector only renders it) is the host of sections 9 and 10:

- **Set, clear, revert.** The inspector sets an override on the selected node (Enter or the Set button;
  a colour swatch beside every colour computed value sets on the picker's `change`), clears one, and
  reverts all. A refused value shows its `TESSERA_CSS_*` code inline next to the field and changes nothing.
  It is not published to the Problems panel: that panel lists the compiler's diagnostics of project files
  and is replaced by every diagnostics run, while a refused override has no file or span.
  Overridden values are marked (`override` badge, `data-origin="override"`) and the section is headed
  `uncommitted`.
- **Commit round trip (10.3).** `style.commit` is `tessera_canvas_patch` (the page supplies the node,
  the destination and, per destination, the class name and CSS file or the token and its value; the
  declarations are the layer's). The module numbers every staged file version 1, so the page reads
  `baseVersions` as "every named file's buffer still equals the text the last successful evaluation
  staged"; if not, it answers `rejected` / `version_mismatch` and changes nothing. Edit offsets are UTF-8
  bytes and are converted to the buffer's UTF-16 units; one that is not on a character boundary is
  rejected (`edit_out_of_range`) before any buffer is touched. Otherwise the edits are applied per file
  (the open file as one editor transaction), the page evaluates the buffers (the `source.update`) and only
  then calls `tessera_canvas_settle(node)`. If the source does not compile, the commit stays open and
  settles after the next successful evaluation. No second commit starts for a node while one is open.
- **Token commits** hand the theme asset over (`tessera_canvas_set_theme`) with the buffer's text right
  before the patch, and the patch edits the theme file.
- **Undo and redo (rule D3).** One Undo only ever touches one history; there is no merged timeline.
  `edit.undo` / `edit.redo` act on the override stack when the canvas or the inspector's controls have
  focus, on the text history when the code editor has focus, and are left to the browser when a text field
  has focus (a value is one override operation only after Enter or blur). Elsewhere (menu bar, palette)
  they act on the domain acted on last. The Edit menu shows the target in its label (`Undo Set color on
  Button`, `Undo typing`) and an empty history is `aria-disabled` but focusable. A commit writes one
  text-history entry per edited file and settles its overrides, so Undo on the canvas afterwards reverts
  nothing of that node; Undo in the editor reverts the commit in one step. A rejected patch writes
  nothing to either history.
- **Known deviation: a settle mismatch.** A `patch_mismatch` is only known after the edit was applied, so
  by then the text-history entry exists (Undo in the editor reverts it in one step); the overrides and the
  override history are kept untouched. A `version_mismatch` rejection applies nothing at all.

## 10. Commit

### 10.1 Request

`style.commit` payload: `node` (NodeRef) plus `destination`:

| `destination` | Extra fields | What is edited |
|---|---|---|
| `"inline"` | none | The `style` attribute of the JSX element for `node` in its component source; it is created if absent. The change affects every instance of that component, because it edits the source |
| `"class"` | `className` (string) | The rule for `.className` in the project CSS file named by `file` (extra field); the rule is appended to that file if missing. The file must already be a project file: a commit never creates a CSS file. If the element does not list `className`, the `className` attribute is edited to add it |
| `"token"` | `token` (string, for example `--accent`) | The value of the existing token declaration in the token file; the node's override must be of a property whose value is `var(<token>)` or the commit is rejected with `reason: "not_token_bound"` |

All of the node's current overrides are committed together. A commit of a node with no overrides
answers `ok: false`, `reason: "no_overrides"`.

### 10.2 `source.patch`

If the commit can be turned into edits, the viewer answers `style.commit.result` with `ok: true` and a
`patchId`, then sends `source.patch` with that `patchId`:

- `baseVersions` maps each affected file path to the file version the viewer used to compute offsets.
- `edits` is the minimal list of TextEdits, non-overlapping, sorted by file and descending offset so
  applying them in order never shifts a later edit. Text outside the replaced ranges (formatting,
  comments, the `// Note: bind::<id>` comments and their handlers) is never part of an edit.
- The patch is atomic: the host applies all edits or none.

If the commit cannot be turned into edits, `style.commit.result` is `ok: false` with `reason` one of
`"no_overrides"`, `"not_token_bound"`, `"no_such_node"`, `"no_such_class_file"`, `"component_invalid"`
(the component has no valid source span to edit), `"stale_source"` (the viewer's version of a file
is older than a version it was told about). No `source.patch` is sent.

### 10.3 Host's answer

The host compares each `baseVersions` entry with the file's current version.

- All equal: the host applies the edits and sends `source.patch.result` with `status: "applied"`,
  followed by a `source.update` with the new texts and incremented versions.
- Any differs: the host applies nothing and sends `source.patch.result` with `status: "rejected"`,
  `reason: "version_mismatch"`. The viewer keeps the overrides so the developer can commit again
  after the newer source arrives. The host may also reject for other reasons (file not writable)
  and put the reason text in `reason`.

Until `source.patch.result` arrives the viewer keeps the overrides. On `applied` and after it has
processed the following `source.update`, it removes the overrides that were committed and checks
that the new IR gives the node the computed values of the committed overrides; if it does not, it
keeps the override and sends a `diagnostic` with `TESSERA_DESIGNER_PATCH_MISMATCH`.

The viewer sends no new `source.patch` for the same node while a patch for it is open.

## 11. Ordering and flow control

- The viewer processes host messages one at a time, in order. A `source.update` never interrupts a
  frame being rendered; its result appears in a following frame.
- The viewer may merge consecutive `style.override.set` requests for the same node and property
  while they are queued, answering every merged request with the result of the last.
- `hover.changed` and `selection.changed` are coalesced to the latest state per rendered frame.
- The viewer never blocks the browser main thread on a host message
  ([AGENTS.md non-negotiable 12](../../AGENTS.md#non-negotiables)); processing that could take
  long runs off the main thread: the viewer runs the front end in a dedicated Web Worker, separate from the
  thread that renders. The worker parses and builds IR for one batch at a time, in arrival order. While a
  batch is being processed, newer `source.update` messages are queued and merged as section 7.2 allows,
  so a result for a version that a later queued message already replaces is discarded and never
  applied. The main thread applies the IR of a finished batch between frames. `source.applied` is sent
  only after that application.

## 12. Errors

`error` payload: `code`, `message`, optional `ref`. Codes:

| Code | Cause |
|---|---|
| `TESSERA_DESIGNER_MALFORMED` | Invalid JSON, missing field, wrong type |
| `TESSERA_DESIGNER_UNKNOWN_MESSAGE` | Unknown `type` |
| `TESSERA_DESIGNER_VERSION` | No common protocol version, or `v` not 1 |
| `TESSERA_DESIGNER_PATH` | A file path is absolute, contains `..`, or is outside the project |
| `TESSERA_DESIGNER_LIMIT` | A message or file exceeds a size limit |
| `TESSERA_DESIGNER_NOT_READY` | A message other than `hello` arrived before `ready` was sent, or a message other than `hello` and `project.load` arrived before `project.load` was answered |
| `TESSERA_DESIGNER_PATCH_MISMATCH` | A committed edit did not produce the expected style (section 10.3); sent as a `diagnostic` |
| `TESSERA_DESIGNER_ENGINE` | An internal engine failure (for example a WebGPU validation error) turned into a report instead of a crash |

An error never ends the session and never leaves the viewer without a frame.

## 13. Security

- The protocol is local-only: the host binds only to the loopback interface or to a transport with
  the same property, and the viewer accepts messages only from the origin that loaded it
  ([`designer.md`](../design/designer.md) section 7).
- A path in any message is project-relative with POSIX separators; the receiver rejects an absolute
  path, a `..` segment or a path that resolves outside the project with `TESSERA_DESIGNER_PATH`.
- The host applies an edit only to files of the project and only to UI sources (`.tsx`, `.jsx`,
  `.css`, token files). It rejects an edit to any other file, including C++ and manifests.
- File text and messages are untrusted input: limits are enforced before parsing and a failure is
  an error message, never a crash.
- No message carries executable code. The viewer executes IR only, never text from a message.
- The canvas viewport is a resource request as much as a size: an extent, a DPR or an edit to a
  device profile is held to one clamp before it can reach a texture (section 15.3, issue #690), so
  no message can ask the preview for a backing store the device cannot create.

## 14. Open questions (no decision yet)

None. Decided and recorded: transports and limits (2.1), front end in a Web Worker (11), pick modifiers (8.1), no CSS
file creation (10.1), and the two decisions below. These were chosen by the assistant as defaults and may be revised
by the project owner.

**State.** V1 has no state snapshot or restore. After a reload the viewer keeps only the selection (section 8.2);
component state starts from its initial values. A `state.patch` message is not defined; adding one is a minor protocol
change.

**Host.** The viewer always works with a host. With no host connection it shows a "no host" status and loads no
project; a mode that reads project files in the browser itself is not part of V1. The studio page is a host: it owns
files in the browser (File System Access API, OPFS or an imported zip) and speaks `postMessage`, while the viewer
still never reads project files ([`designer-studio-v1.md`](designer-studio-v1.md) section 4).

## 15. Tests

- Handshake: version match and mismatch, messages before `ready`, repeated `hello`.
- Envelope: malformed JSON, unknown `type`, unknown fields ignored, wrong `v`.
- Source sync: stale versions ignored, batch merging, `Invalid` and `never_valid` components, diagnostics replaced per
  file, CSS partial application.
- Picker: hover coalescing, click consumed, selection by source offset, restore after reload with match, with ancestor
  fallback, and with none. Modifiers: plain, `Alt`, repeated `Ctrl`/`Cmd` click up the ancestors.
- Style: override validation errors, precedence over inline and author, clear/revert/undo/redo, merge of queued sets.
- Commit: each destination, atomic multi-file patch, edit ordering, comment and `bind::` preservation,
  `version_mismatch`, `PATCH_MISMATCH` detection, patch round trip gives the same IR and clears the override
  ([`designer.md`](../design/designer.md) section 9).
- Security: path rejection, edit to a non-UI file rejected, oversized input.
- Transport limits: message over 8 MiB, file over 1 MiB, 65th open request, wrong `Origin`.
- Worker: a result superseded by a newer queued `source.update` is never applied; `source.applied` follows
  application.
- Studio host: `postMessage` session from the page, `asset.update` with `url`, `theme.applied` after load and after a
  theme change, and a project imported from a zip.
- `platform.event`: every type of section 5.1 delivered through the injector, the replies compared with the native
  scripted run (input parity), an unknown type and a bad value refused with their codes, Back on a one-route app
  closing it and `relaunch` starting cold, `home` then `resume` keeping state, and process death after `home`
  relaunching with the saved cells.
- `resource.control`: fallback on open, resolve restores the content, a stale epoch dropped with no frame, a refresh holding the content with `isPending`, a failure keeping the data (`scene_pending`, `preview_resource_controls.mjs`).
- `viewport.set` locale/direction/text scale: applied to text measurement and layout, omitted fields keep their
  previous value, and an invalid tag or a non-positive `textScale` is rejected with `TESSERA_DESIGNER_MALFORMED`.

### 15.3 Canvas viewport limits (issue #690)

The canvas is sized from a typed size, a device profile's DPR or a raw `viewport.set`, so every path is held to one
rule (`tools/codegen/canvas_viewport_request.cpp`, and `canvas-viewport.ts` on the page): extent 1..8192 logical px,
DPR 0.01..4, and a 256 MiB ceiling on extent x DPR x 4 bytes. A value over a limit is **clamped and reported**
(`clamped: true`, and the pane names the device it got); a zero, negative or non-finite value is **refused** with
`TESSERA_DESIGNER_LIMIT` and leaves the running picture alone. The byte cap reduces the DPR, never the logical extent,
so a clamp cannot move an `@media` breakpoint. Tests: `canvas_viewport_limit`, `preview_viewport_limits.mjs` (the same
table).
