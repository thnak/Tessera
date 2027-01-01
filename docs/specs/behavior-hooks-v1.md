# Behavior hooks v1

Status: Accepted, implemented (owner, 2026-12-15, #1794); normative. Specifies the `behavior` hook kind of
[ADR-064](../../decisions/ADR-064-astryx-style-component-system.md) item 7; the rationale and the work
order are in [`behavior-hooks.md`](../design/behavior-hooks.md). Terms: a **behavior** is an engine
class that owns focus, keyboard, press, scroll or overflow logic for one element; a **behavior hook** is
the TSX call that creates one; an **instance** is one behavior created for one component instance; an
**output** is a value the behavior reports back; the **registry** is the engine's table of behaviors.

## 1. Scope and what already exists

This spec adds one lowering kind to the library hook manifest of
[`jsx-subset-v1.md`](jsx-subset-v1.md) section 7.1, one IR list to
[`ir-v1.md`](ir-v1.md) section 2 and the rules between them. It does not change the core hooks, the
handler forms of `jsx-subset-v1.md` section 9 or the expression grammar.

State of the code (updated 2026-12-15, #1794; the spec was first written before any of it existed):

- The built-in hook manifest is `src/compiler/analyzer/hooks-manifest.json`, read by
  `src/compiler/analyzer/src/hook_manifest.cpp` and embedded in the rules library at build time
  (`src/compiler/rules/CMakeLists.txt`). It declares 6 `environment` hooks (`useTheme`,
  `useThemeState`, `useBreakpoint`, `useReducedMotion`, `useMediaQuery`, `useResource`) and 18
  `behavior` hooks (`useFocusTrap`, `useListFocus`, `useScrollLock`, `useHotkeys`, `useClipboard`,
  `useClipboardRead`, `useOverflow`, `useElementSize`, `useIntersection`, `useDocumentTitle`,
  `useWindowEvent`, `useInteractiveRole`, `useAnnounce`, `useTransition`, `useDeferredValue`,
  `usePressFeedback`, `useMenuAim`, `useDraggable`, `useDropTarget`, `useFileDialog`;
  `useDraggable` and `useDropTarget` are specified in [drag-and-drop-v1.md](drag-and-drop-v1.md),
  `useFileDialog` in section 12.1).
- The front end (`src/compiler/rules/src/hooks.cpp`) recognizes the core hooks of `jsx-subset-v1.md`
  section 7 and every manifest hook; an unknown `use*` is `TESSERA_REACT_UNKNOWN_HOOK`.
- Lowering (`src/compiler/lowering/src/binding_lowering.cpp`) and code generation
  (`src/compiler/codegen/src/hooks/emit_behaviors.cpp`, `emit_behavior_options.cpp`,
  `emit_behavior_outputs.cpp`, `emit_behavior_callbacks.cpp`, `emit_node_behavior.cpp`) implement
  sections 3 to 9; the tests are `behavior_*_tests`, `codegen_behaviors_*_tests`,
  `lowering_behaviors_tests` and `hook_manifest_tests`. The manifest file is the source of truth for
  the hook list; the list above is a snapshot.

## 2. Call form

A behavior hook call is one `const` binding of the whole value at the top level of the component body,
before the `return`, under the placement and order rules of every hook (`TESSERA_REACT_HOOK_ORDER`):

```tsx
const trap = useFocusTrap(trapRef, { active: open, onEscape: () => setOpen(false) });
```

- The leading arguments are the **targets**, in the manifest's order: each is the name of a `useRef` of an
  element type the hook allows for that position (a Popover hook takes `trigger` and `floating`).
  Every manifest target is required; there is no optional target.
- The last argument is an **options** object literal, optional when every option has a default.
- A hook with no outputs may be called as a bare statement `useFocusTrap(...);`; one with outputs must
  bind them (an unused binding is allowed, so a hook never changes shape by use).
- No destructuring, no spread, no computed keys, no more arguments. The same hook called twice with the
  same first target is `TESSERA_BEHAVIOR_DUPLICATE` when the hook is exclusive (section 7).

## 3. Manifest entry

The manifest `schemaVersion` becomes `2`; every version-1 entry stays valid under 2 (a reader of
version 2 accepts both, a reader of version 1 rejects 2 with `TESSERA_JSX_MANIFEST_VERSION`, which is
the existing refusal rule). A `behavior` entry:

| Field | Type | Meaning |
|---|---|---|
| `name` | string | `use` plus an uppercase letter; unique across all hooks; not a core hook name |
| `params` | array | One or more `ref` parameters first, then at most one `options` parameter |
| `ref` parameter | `{ "name", "kind": "ref", "element": <intrinsic name or "any"> }` | A target and the element types it accepts; names are unique |
| `options` parameter | `{ "name", "kind": "options", "fields": [Field] }` | The options object |
| `Field` (value) | `{ "name", "ts", "ir", "default"? }` | A reactive option. `ts` is a type of [`jsx-subset-v1.md`](jsx-subset-v1.md) section 5, `ir` an IR type; a closed token type is `ts: "\"a\" \| \"b\""`, `ir: "string"` |
| `Field` (callback) | `{ "name", "kind": "handler", "payload": [{ "name", "type" }] }` | A callback; `payload` is the IR types the engine passes, in order |
| `returns` | `{ "fields": [{ "name", "ts", "ir" }] }` | The outputs; omitted for a hook with none |
| `lowering` | `{ "kind": "behavior", "behavior": <registry name>, "exclusive": bool }` | `behavior` names a registry entry; `exclusive` defaults to `false` |

Rules for the manifest itself (a build-tool error, never a user diagnostic): every `behavior` value is
in the registry; every `ir` is a V1 type (`bool`, `int`, `float`, `string`, `length`, `color`,
`optional<T>`); field names are unique and lower camel case; a `handler` payload type is a V1 type. A
unit test loads the manifest and the registry and fails on any mismatch, so the two cannot drift.

Who may declare: only the framework's built-in manifest (the file named in section 1). A project or a
package cannot add entries, and `TESSERA_REACT_CUSTOM_HOOK` is unchanged. Package-declared hooks, for
the component hooks of ADR-064 item 7, are a separate decision and are not specified here.

## 4. Arguments

| Argument | Accepted | Evaluated |
|---|---|---|
| Target | An identifier bound by `useRef<T>(null)` where `T` is allowed by that parameter's `element`; two targets of one call must be different refs | Once, at attach |
| Value option | A pure expression ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 8) of the declared type; an omitted option takes `default`; an option with no default is required | On every component update |
| Callback option | A setter-call arrow (section 9.2) or the name of a declared handler or native handler (section 9.3) | Once, at build; the callback is invoked, never re-created |

- A value that is not of the declared type, an extra or unknown option, a missing required option, a
  non-literal where a closed token is declared and an expression that reads an output of the same hook
  are `TESSERA_REACT_HOOK_ARG` (the message names the option and the expected type).
- A callback payload parameter is typed from the manifest; an arrow may declare fewer parameters than
  the payload, never more (`TESSERA_REACT_HOOK_ARG`). A callback option that is neither an arrow nor a
  name is `TESSERA_REACT_HOOK_ARG` too, as is an arrow written for a value option.
- A callback is never required, and a callback field is declared after every value field (the manifest
  loader refuses the other order). An omitted callback is **not written** into the IR `args`, because
  args are positional and the engine treats a missing trailing arg as "no handler".
- An inline arrow becomes a `handler::N` numbered after every declared handler of the component (and
  before the ones written in JSX); the name of a declared handler resolves to its own `handler::N` or
  `bind::` id, and an undeclared name is `TESSERA_IR_UNRESOLVED`.
- A value option may read props, state, animated values, other hooks' outputs declared earlier, and
  locals; hooks declared later cannot be read (declaration order, as for state).

## 5. Outputs

- Each output is a read-only value of its declared type, readable in any pure expression, in JSX and as
  an effect dependency (the dependency rules of `component-model-v1.md` section 2 apply as for state).
- A reference id of an output is `beh::<name>.<field>`, where `<name>` is the local name the hook call
  was bound to and `<field>` the output name (dotted, as a record field is). A hook called as a bare
  statement is named `beh::<hook>_<n>` with `n` counting from 1.
- When the engine changes an output the component is marked updated, exactly as for an `environment`
  value ([`component-model-v1.md`](component-model-v1.md) section 5). Several changes inside one input
  dispatch cause at most one update.
- Before the first attach, and after the target is detached, an output has the value its manifest field
  declares as its `default`, or the IR zero value (`false`, `0`, `""`) when none.

## 6. IR

The component gains an optional `behaviors` array ([`ir-v1.md`](ir-v1.md) section 2; omitted when
empty, so a component without behaviors writes the bytes it wrote before and every committed IR golden is
unchanged; additive, `irVersion` stays `1`):

```json
{ "id": "beh::trap", "hook": "useFocusTrap", "behavior": "focus_trap", "exclusive": true,
  "targets": [ "ref::trapRef" ],
  "args": [
    { "name": "active", "expr": { "kind": "ref", "id": "state::open" } },
    { "name": "restoreFocus", "expr": { "kind": "literal", "value": true } },
    { "name": "onEscape", "handler": "handler::1" } ],
  "outputs": [ { "name": "active", "type": "bool" } ],
  "source": { "file": "ui/Dialog.tsx", "offset": 310, "length": 96, "line": 14, "column": 3, "endLine": 14, "endColumn": 99 } }
```

- A hook with no `ref` parameter (`useHotkeys`, `useTransition`) writes `"targets": []`; the validator does
  not require a target.
- `transition` (`useTransition`) and `deferred_value` (`useDeferredValue`, one `value` arg, one output `value`
  typed like the deferred state) are registered engine behaviors, but the generated base reads the
  component's own `TransitionMark` and `DeferredScalar` instead of an `Instance`
  ([`pending-ui-v1.md`](pending-ui-v1.md) sections 5, 6, 10.3 and 12). A behavior with no target attaches through
  `Instance::attach_untargeted` (`attach` refuses an empty target set on purpose).
- `args` lists every manifest field in manifest order, including defaulted ones (written as literals), so
  a consumer needs no manifest to evaluate a behavior; the one exception is an omitted callback option, which is not written.
- A callback arg holds a `handler` id (`handler::N` for an inline setter handler, or a `bind::` id for a
  native handler, [`ir-v1-expr.md`](ir-v1-expr.md) section 6).
- Ids: `beh::` entries are unique, in declaration order. The reference ids section of `ir-v1.md` gains
  `beh::<name>.<field>`.
- Determinism ([`ir-v1-expr.md`](ir-v1-expr.md) section 11): arrays keep declaration order; `exclusive`
  is copied from the manifest so the validator needs no manifest either.

**How the full arg list is produced.** The source writes only the options it sets, so lowering walks
the manifest's `options` fields in manifest order and, for each one, takes the written expression when
the source wrote it and the manifest's `default` as a literal when it did not. A field with neither is
`TESSERA_REACT_HOOK_ARG` at analysis time, before lowering runs. The analyzer also rejects a written
key the manifest does not declare: without that check a typo (`{ actve: open }`) would silently read
the default and the trap would never turn on.

Validation (section 9 of `ir-v1-expr.md` gains these hard errors): a `beh::` id that is duplicated; a
`targets` entry that is not a `ref::` of the component; an arg name that is duplicated; an expression that
does not type-check against its field type; a `handler` that does not resolve; a `behavior` name unknown
to the registry (`TESSERA_BEHAVIOR_UNKNOWN`, at generation time, not in the IR validator).

## 7. Diagnostics

All are errors. New codes are registered in `diagnostic_registry.hpp` with a fixture, and
`tests/golden/jsx/diagnostics-registry.txt` is updated in the same change.

| Code | When |
|---|---|
| `TESSERA_REACT_HOOK_ARG` | An argument is not of the declared kind or type (section 4) |
| `TESSERA_BEHAVIOR_TARGET_KIND` | A target ref's element type is not allowed by the manifest for that position |
| `TESSERA_BEHAVIOR_TARGET_UNUSED` | A target ref is not attached to any element of the component's output |
| `TESSERA_BEHAVIOR_DUPLICATE` | Two calls of an exclusive hook share their first target |
| `TESSERA_BEHAVIOR_UNKNOWN` | Generated code names a behavior the engine registry lacks; reported by codegen at generation time (build tooling, not a source error) |

## 8. Runtime contract

A behavior implements the engine interface of `include/tessera/ui/behavior/behavior.hpp`:

| Call | Contract |
|---|---|
| `attach(Targets, Args)` | Called when **every** target ref holds a node (one node per target, in manifest order). May allocate. Registers listeners with the focus, input and accessibility services. May not invoke a callback. |
| `update(Args)` | Called when the hash of the evaluated value options changed (section 9). No allocation. May not invoke a callback. |
| `refresh(Args)` | Called after an input dispatch that changed the scene but not the component's options. Recomputes the outputs from the interaction state; does not change the options hash. No allocation. May not invoke a callback. |
| `tick(now_s)` | Called once per frame with the runtime clock, for a behavior whose outputs expire (a Toast timer, the clipboard "Copied" reset, `useMenuAim`'s idle threshold). No allocation. May not invoke a callback. A behavior with no deadline ignores it (the default is a no-op), so a component with only deadline-free behaviors pays nothing. A behavior with a deadline asks the host for an absolute wake instant through `Services::deadline` (`DeadlineSink::request_deadline(owner, at_s)`); passing infinity disarms. |
| `detach()` | Called before the target node is destroyed, when the ref becomes empty, and at unmount. Removes every registration. Idempotent. |
| `outputs()` | Returns the current outputs; read by the component after each dispatch and update. |

**Why `refresh` is a second trigger, not a convenience.** `update` fires on an options change, which
is the right rule for a behavior whose outputs are a function of its options. It is the wrong rule
for one whose outputs are a function of *interaction state*: `press_feedback` has no options at all,
so its hash never changes and a hash-only update would skip it forever, leaving a Button that never
reports itself pressed. `refresh` is the scene-driven trigger. It deliberately does not touch the
stored hash, so a scene-driven refresh cannot defeat the option-driven skip. A behavior with no
interaction-state outputs simply recomputes the same values.

Lifecycle rules:

1. **Order.** Attach in declaration order; detach in reverse. Two behaviors on one element never see
   each other.
2. **Conditional target.** When a target element is a conditional child, the behavior attaches when
   all its refs are non-null and detaches as soon as any becomes null; outputs return to their
   defaults. A behavior is therefore never attached to a destroyed node, and never half-attached.
3. **Callbacks** run synchronously inside the input dispatch that caused them, on the UI thread, with
   the normalized payload; a callback never runs inside `attach` or `update` (a state change made there
   is deferred to the next dispatch).
4. **Time.** A behavior reads the clock only through the runtime clock interface
   (`src/runtime/clock.*`), so a `ManualClock` test is deterministic. No wall clock, no threads.
5. **Memory.** Instances live in bounded slots counted from the IR (as `useEffect` slots,
   `component_lifecycle.hpp`). Mount, update and unmount of a component allocate nothing after the
   first attach.
6. **Platform.** A behavior reaches the platform only through the HAL services (focus, clipboard,
   accessibility bridge); it never sees a window handle or swapchain (ADR-020).
7. **Reduced motion and platform profile** (ADR-034) are read from the engine services, never from
   behavior arguments.
8. **Deadline wake** (ADR-144, issue #1890). A behavior that expires on time requests an absolute
   runtime-clock instant through `Services::deadline`. The host owns a fixed `DeadlineTable` and
   joins the earliest deadline into its idle wait (`WindowHost` run/pump and device group,
   `WebAppDriver`, `TestApp`, preview session); the wake ticks the behaviors and parks again with no
   extra presents. Leaving the state, reaching the threshold and detaching request infinity.

## 9. Generated code

Code generation follows the `useService` precedent (`emit_services.cpp`): emission is conditional on
`component.behaviors` being non-empty, so every committed `.g.hpp` golden of a component without
behaviors stays byte-identical. For a component with behaviors the generated base has:

- one private member per behavior of type `tessera::ui::behavior::Instance`, named from its id, plus
  the evaluated options the refresh pass reuses;
- a public `attach_behaviors(tessera::ui::InputRouter&)`, `refresh_behaviors()`,
  `tick_behaviors(double now_s)` and `detach_behaviors()` set the owner calls;
- one read accessor per output, used by the expressions that reference it. No accessor for an instance
  is public: the developer class derived from the base sees none of it (ADR-040 item 6). A TSX
  binding that collides with a generated behavior member is the usual `TESSERA_CODEGEN_UNSUPPORTED`.

**Why attach is a separate call and not part of `build()`.** A target is a `useRef`, and a ref is
assigned *during* `build()` as the walk reaches its node. A behavior whose target is a later sibling
therefore has no node yet when `build()` starts, and one inside a conditional branch or a list item
has no node at all until that branch or item is realized. Attaching inside `build()` would either
attach to a null target or force the generator to reorder the walk around the behavior list. The
owner instead calls `attach_behaviors()` once the tree is built, which is the same point at which it
calls `attach_scheduler()` and `attach_layout_observers()`, and the rule "attach only when every
target holds a node" then falls out of `Instance::attach` rather than being re-implemented per
component.

The three calls are:

| Call | When | What it does |
|---|---|---|
| `attach_behaviors(router)` | once, after `build()` | evaluates each value option, then attaches each behavior in declaration order through the router |
| `refresh_behaviors()` | after an input dispatch | recomputes every attached behavior's outputs from the interaction state, without consulting the options hash; when an output changed it marks the component dirty and schedules an update, so bindings that read it repaint |
| `tick_behaviors(now_s)` | once per frame, at the top | forwards the runtime clock to every behavior's `tick`, so a deadline advances exactly once per frame (issue #1376); no-op for a behavior with no deadline. The host also joins an armed deadline from `Services::deadline` into its next wake (ADR-144) |
| `detach_behaviors()` | before the tree goes away | detaches in reverse declaration order; idempotent |

The router is the only service a behavior needs: it owns the scene's `FocusManager` and its
`KeyBindingRegistry`, so a focus, keyboard or press behavior reads everything through it and never
sees a window handle (ADR-020).

Callback options are emitted as the thunks `bind::` handlers use, so a callback needs no new
mechanism: the option is a 1-based handler id, and a component with a callback option also gets
`dispatch_behavior_accelerator(fired)`, which asks each behavior `handler_for_binding(fired)` and runs the
handler in a switch (a `CallbackPayload`, section 9.1, is read from the same behavior right after) (the owner passes `InputDispatchResult::accelerator_fired` after a dispatch). A value option is evaluated once at attach, not per pointer move: a behavior's options are
component state, and the scene-driven `refresh` trigger is what covers interaction state.

**Windowless capture.** `capture_frame` and `capture_sequence` bind behaviors when
`CaptureOptions::bind_behaviors` is set, which `capture_behaviors(options, component)`
(`tessera/app/capture_behaviors.hpp`) does. The rig binds after `configure_host`, calls
`tick_behaviors` before every frame on its manual clock, runs the post-layout refresh as a window
does, and detaches before `before_teardown`. `capture_frame` then runs up to
`kCaptureSettleFrames` (8) extra frames while state changes are queued, so a chain of measured
sizes is painted settled; this needs `CaptureOptions::scheduler`. Window services (title,
clipboard, file dialogs, media, the device a `Lottie` element paints with) are absent. The
`--capture` of a `tessera new` app and the gallery use it. Verified by `app_capture_behaviors`.

### 9.1 Callback payload

A callback with a `payload` list is called with a `CallbackPayload` (`behavior.hpp`): up to four
values (`bool`, number, string, or a `KeyEvent`/`PointerEvent` record carried by value, the
`OutputValue` kinds) in manifest order, in a fixed array, so
reporting one allocates nothing. The behavior fills it in `payload_for_binding(fired)`, owning any
text it points into; the owner reads it right after `handler_for_binding` and converts it before
returning to the loop. The generated base maps each handler parameter, in order, to the payload value
at the same position by IR type (`bool`, `int`, `float`, `string`, `KeyEvent`, `PointerEvent`) and checks the count and every
value's kind first: a payload that is short or of another kind runs nothing. The preview binds the
same values by parameter name. A record parameter takes
`payload.values[n].key_event` / `.pointer_event` (`push_key`/`push_pointer`; no allocation, no string
view) and is a `const tessera::ui::KeyEventInfo&` in the handler; the preview binds the same value as
an `eval::Value` record of the schema's fields (#1188). A handler with more than four parameters, or any
other record parameter, is a code generation error that names the callback; a handler with no parameter is called with an empty `Event`. A `string`
handler parameter is `const std::string&` and only a behavior callback passes it (a native event
handler that takes one is refused).

**Nested components (#1174).** The triple recurses. A component that instantiates a component using
behaviors, directly or transitively, gets the same three methods even when it calls no behavior hook
itself, and each forwards to the instance: `attach_behaviors` and `refresh_behaviors` in declaration
order after the component's own behaviors, `detach_behaviors` in reverse before them. Per-item
instances in a list template forward through the item tables; the owner keeps the router it was
attached with, so an item created later attaches at once and a removed item detaches before it
unmounts. A component whose instances use no behavior keeps its exact previous bytes. The
`dispatch_behavior_accelerator` seam recurses the same way (#1217): after its own callbacks the
owner asks each instance that has behaviors, static ones in declaration order and then the per-item
ones, through `tessera::ui::dispatch_behavior_accelerator_of`, and returns true at the first
handler that ran. An owner with no callback of its own but an instance with behaviors still gets the
member.

**The owners (#1183).** An output that moved on a refresh marks the component dirty and schedules an
update (`Instance::refresh` returns the change), so a binding that reads the output re-renders. The
owners call the triple on the root component through `tessera/ui/scene/behavior_forward.hpp`
(`attach_behaviors_of` and friends: `requires`-checked, a no-op for a component with no behaviors):

| Owner | How |
|---|---|
| window driver and generated apps, the gallery and click-demo | `auto behaviors = tessera::app::bind_behaviors(host, component)` (`tessera/app/behavior_host.hpp`) after `build()` and the `WindowHost`; it installs `WindowHost::set_input_hook`, which `InputPump` runs once per consumed batch with the accelerators that fired (`InputPump::fired_accelerators`, bounded, allocation-free), and detaches on scope exit |
| the Wasm web driver (`WebAppDriver`, `src/app/web_driver.hpp`, #1200) | the same `bind_behaviors(driver, component)` overload over `HostBehaviorBinding` (`tessera/app/behavior_binding.hpp`, the host-neutral protocol `WindowHost` shares); `WebAppDriver::set_input_hook` is the pump's post-dispatch hook. The driver also registers a key claim on `WebHost`: `tessera_web_key` returns 1 when `InputRouter::accelerators().matches` owns the chord, and the page then cancels the browser default (Ctrl+S's save dialog) synchronously, since the event itself dispatches one frame later. A Ctrl/Meta chord nothing registered stays with the browser |
| `tessera::testing::TestApp` | `mount(component)` attaches to the app's router and every pumped input refreshes and dispatches |
| the preview session | its own slot list (section 10) |

The generated base includes only the header of each behavior it uses and attaches it through
`tessera::ui::behavior::create_<behavior>` (issue #1559): the per-behavior factory lives in that
behavior's translation unit, so a component using one behavior links only that translation unit,
not the name registry or the other behaviors (`hook_link`). The name-based overloads are kept for
preview and tests and live in their own translation unit.

A consumer of a generated base that uses a behavior hook (directly or through a library component)
links `tessera_behavior`; `tessera_app_window` and `tessera_testing` already do.

## 10. Preview

The design-time preview builds scenes from IR with a seeded scope (`tools/codegen/scene_build.cpp`) and
dispatches handlers into it (`scene_session.cpp`). It drives the **same** `behavior::Instance` the
generated base does (`tools/codegen/scene_session_behavior.cpp`): one instance per IR `behaviors`
entry, built from the same registry, attached to the node each target `ref` resolved to, and
refreshed after a dispatch, in the native preview and in the Wasm canvas, with the same lifecycle
rules (section 8). A behavior whose targets are not all present attaches nothing, exactly as in a
generated base. `scene_behavior` proves a pointer press reaches the behavior through the session's
own dispatch.

A behavior output read in an expression reaches the tree: after every dispatch the session writes
each attached instance's outputs into the scope (`beh::<name>.<output>`) and, when one changed,
re-evaluates the tree (bounded to three rounds), replaying the last pointer position as a move so the
hover the output came from survives the rebuild. While a pointer is down the rebuild is deferred (it
would reset the router and drop the press), so an expression that paints `pressed` shows the new
value from the next rebuild, not during the press; `hovered` and `focused` follow live.
`scene_behavior` pins the hovered case.

A callback arg is passed as a 1-based handler id into a per-behavior table (the generated base numbers the
component's callback args the same way), and a fired accelerator binding is mapped back through
`Instance::handler_for_binding` to run the IR handler in `PreviewSession::dispatch`, with the handler's
parameter bound by name from `Instance::payload_for_binding` (the same kinds the generated base accepts)
([`use-hotkeys-v1.md`](use-hotkeys-v1.md) rule 13). A behavior with no target attaches through
`attach_untargeted` in the preview too. One gap the preview still has, stated so a user is not
misled: a behavior the registry lacks is reported in the session's error list rather than failing the build, because the
manifest test is what catches that before a user runs anything.

## 11. Versioning

- The manifest `schemaVersion` is `2` when it contains a `behavior` entry (section 3).
- `behaviors` is additive: `irVersion` stays `1`. A V1 consumer that does not know the field would
  reject a module that has it; the compiler, the evaluator and the code generator ship together, so
  that is the accepted risk, as for `types` and `record` ([`ir-v1-expr.md`](ir-v1-expr.md) section 12).
- Adding a behavior hook, changing a signature, an output or a default is a change to the manifest, the
  registry and the hook's own spec together (section 12).
- Versions are tabulated in [`versioning-v1.md`](versioning-v1.md).

## 12. Per-hook spec and tests

Each library hook has its own contract spec (name, arguments, guarantees, accessibility; the format of
the component spec template, sections 4, 5 and 8, in [`components/_template.md`](components/_template.md)), and tests at these layers:

| Layer | What it proves | Where |
|---|---|---|
| Behavior | Every rule of the hook's spec, with a scene, the manual clock and injected input | `tests/unit/behavior_<name>_tests.cpp` |
| Manifest | The manifest entry is valid and the registry has it | one shared test |
| Analyzer | Accept and reject tables for each section 7 code | next to `lowering_hooks_*` |
| IR | Lowering output and the JSON writer, with `tests/golden/ir/` | next to the IR goldens |
| Codegen | The generated base for a component with behaviors (new golden), and byte identity for one without | `tests/golden/codegen/` |
| Preview | The session drives the instance and outputs update | `tests/unit/scene_behavior_tests.cpp` |

### 12.1 `useFileDialog`

`useFileDialog({ open, mode, title, accept, multiple, suggestedName, onFile, onClose })` shows the
operating system's file dialog (issue #1905). It takes no ref.

- The dialog opens on the rising edge of `open`. A component sets `open` from the handler that asks
  and clears it in `onClose`.
- `mode` is `open` (default), `save` or `folder`. `accept` is a comma-separated list of extensions
  (`"png,.jpg"`); a MIME type is ignored, and an empty list shows every file. `multiple` applies to
  `open`, `suggestedName` to `save`.
- When the dialog closes, `onFile(path, name, index, count)` runs once per chosen file, at most 16,
  then `onClose(count)`. A cancel is `onClose(0)`.
- Outputs: `pending` while the dialog is up, and `failed` when the last one could not be shown or
  could not report (no dialog on this platform, one already open, a path the shell module refuses,
  [platform-shell-v1.md](platform-shell-v1.md) section 8).
- A dialog never blocks the UI thread. An answer that arrives after the component unmounted is
  dropped.

The window driver serves it with the shell module's Win32 and Linux (XDG portal) back ends, made on
the first dialog. Web and Android report `failed`. In a test, `TestApp::file_dialogs()` records the
request and `choose` answers it.

## 13. Verification map

Every normative rule in this spec has a test. The per-hook specs carry their own maps; this table is
the machinery's.

| Section | Rule | Test |
|---|---|---|
| 3 | the manifest parses a `behavior` entry with its provider, options and outputs | `hook_manifest` |
| 3 | the manifest, the engine registry and codegen's provider table agree on every provider name | `hook_provider_manifest` |
| 4 | a `ref` argument must name a `useRef` binding | `lowering_behaviors` |
| 4 | an `options` argument must be one object literal | `lowering_behaviors` |
| 4 | an unknown option key is `TESSERA_REACT_HOOK_ARG` | `lowering_behaviors` |
| 4 | a field with no default is required | `lowering_behaviors` |
| 4 | the lowering emits `args` in manifest order, with the manifest default when the source omits one | `lowering_behaviors` |
| 5 | an output's IR type comes from the manifest, not a hardcoded `bool` | `lowering_behaviors` |
| 6 | a behavior hook lowers to one `behaviors[]` entry | `lowering_behaviors` |
| 6 | an output read lowers to a `beh::` reference | `lowering_behaviors` |
| 6 | `beh::` resolves in the validator | `ir_validate` |
| 7 | a duplicate behavior on one target is `TESSERA_BEHAVIOR_DUPLICATE` | `lowering_behaviors` |
| 7 | an exclusive hook on one target is refused twice | `lowering_behaviors` |
| 8 | attach/update/detach are the only calls the base makes | `codegen_behaviors` |
| 8 | `refresh` recomputes without the options hash | `codegen_behaviors` |
| 8 | a behavior may not invoke a callback | `codegen_behaviors_runtime` |
| 9 | the generated base declares `attach_behaviors`/`refresh_behaviors`/`detach_behaviors`, and they recurse into nested components | `codegen_behaviors`, `codegen_nested_behaviors_runtime` |
| 9 | attach is a separate call, not part of `build()` | `codegen_behaviors` |
| 9 | the attach call names the behavior's factory and the target nodes, and includes only that behavior's header | `codegen_behaviors`, `hook_link` |
| 9 | an output has a read accessor | `codegen_behaviors` |
| 9 | the generated base compiles and runs against the real engine | `codegen_behaviors_runtime` |
| 9 | the hosts attach, refresh and detach the root through the pump hook; `InputPump` reports fired accelerators | `input_pump_behavior`, `app_window_behavior` |
| 5, 8 | a behavior output (`aim.leaving`) is a valid effect dependency and hashes the generated accessor | `rules_effect_deps`, `lowering_behaviors`, `codegen_behaviors` |
| 8 | a behavior deadline wakes an idle host and `useMenuAim` reports idle at exactly 150 ms on a manual clock | `menu_aim`, `host_behavior_binding` |
| 9 | the library Button (`usePressFeedback`) reports `pressed` through a parent | `library_button_runtime` |
| 10 | the preview session drives a behavior the same way the base does | `codegen_behaviors_runtime` |
| 4, 8 | `useDraggable` / `useDropTarget` lower, attach and fire through the pump | `drag_drop`, `dnd_tsx` |
| 12.1 | `useFileDialog`: rising edge, callbacks, cancel, failure, late answers; the shell mapping | `file_dialog`, `app_file_dialogs` |
| 12 | every hook has a spec with a verification map | the `docs` gate (link and index check) |

## 14. Open items

- Opaque handle outputs and package-declared hooks are not part of V1: the Table plugins of ADR-064
  item 8 are typed props, not hooks that return a handle ([`behavior-hooks.md`](../design/behavior-hooks.md)
  sections 8 and 10). Both can be added later without changing this spec's entries.
