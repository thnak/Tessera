# Compiler: JSX/TSX -> IR -> C++

Status: Big Step C is under way. The JSX/TSX front end (`src/compiler/analyzer`,
[`jsx-frontend.md`](jsx-frontend.md)), AST -> IR lowering (`src/compiler/lowering`), the IR
(`src/compiler/ir`), the C++ code generator and `tessera_codegen` CLI (`src/compiler/codegen`) are
implemented: state/effects/refs, text and metadata interpolation, inline styles, conditionals, keyed
lists, controlled text inputs, virtualized collections, component composition and the static
`children` slot generate. Codegen has exactly one output shape, decided in
[ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md): a generated
`gen::<Component>Base<Self>` header plus a developer-owned class that the generator never rewrites.
Still open: see Deferred below; instance placement is [`compiler-node-state.md`](compiler-node-state.md).

The compiler is build-time only. It never ships in a production app and never executes
arbitrary JavaScript from components.

## 1. Goals

- Accept standard React/JSX syntax for the supported subset.
- Reject unsupported constructs loudly with source locations.
- Produce a neutral, versioned IR (ADR-007).
- Generate readable, deterministic C++ (a generated base plus a developer class per component).
- Keep developer C++ outside the generated output entirely, so no merge is needed (ADR-040).
- Be incremental and cache-friendly.

## 2. Pipeline

```text
tessera.json
  -> validate config, load/validate ui/elements.json + shader manifest, discover sources
  -> own JSX/TSX front end (lexer/parser, ADR-036)
  -> Tier 1: React rules -> Tier 2: bindings + node lowering
  -> IR (docs/specs/ir-v1.md) [optimize passes, ADR-097] -> IR validation
  -> codegen (<Component>.g.hpp, ADR-040) + scaffold missing developer files
  -> automation manifest + report
```

Each stage has a stable diagnostic code and source span. A component that fails validation is
not partially generated. The optimize stage ([ADR-097](../../decisions/ADR-097-compiler-analysis-and-pass-pipeline.md), [inventory](compiler-optimizations.md)) is the ordered list of IR passes; its first pass, windowing, runs from lowering.

## 3. Front end (own parser)

Decision: ADR-036. Tessera has its own lexer/parser for a defined JSX/TSX subset; SWC, oxc,
tree-sitter, and Node.js are not used.

- input: `.tsx`/`.jsx`, restricted to the subset defined in
  [`jsx-subset-v1.md`](../specs/jsx-subset-v1.md)
- output: a normalized module AST (components, imports, JSX nodes, expressions, source spans)
- C++, static, deterministic; stable diagnostic codes, spans, and suggested fixes
- unsupported syntax is a hard error naming the construct (no best-effort parsing)
- no parser AST type may leak into the IR or codegen; the IR does not depend on the parser
- the same front end library is linked into the native CLI (C++ code generation) and into the
  browser designer's Wasm engine (live view, `decisions/ADR-037-self-contained-wasm-designer.md`),
  so both produce the same IR; it must be portable C++ (no OS/thread/file
  assumptions) and support error-tolerant, component-granular parsing for live typing
- tests: corpus, fuzzing, diagnostics goldens, byte-identical determinism

Fidelity: the model is React-like, not React-identical. The compiled UI aims to look like the
web version for the supported subset (see the stylesheet compatibility matrix), but parity with
React + browser is a goal, not a guarantee.

## 4. Tier 1: React rules

Validate before lowering:

- valid JSX/TSX and imports
- hooks called unconditionally at the top level, stable order
- allowed hooks: `useState`, `useEffect`, `useRef`, `useAnimatedValue` plus built-in library
  hooks declared in the built-in hook manifest (typed signatures, same ordering rules; ADR-036;
  format in [`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 7.1)
- custom hooks expand per call site and never reach the IR ([`custom-hooks-v1.md`](../specs/custom-hooks-v1.md)); no context, suspense, portals, or dynamic component types
- error boundaries are supported wrappers; codegen guards boundary entry points
- state setters are used in event handlers/effects, not during render
- effects have static dependency arrays; no missing/extra deps (V1: exact matching)
- conditionals/loops are statically analyzable (no arbitrary runtime expressions)
- no side effects in render
- binding annotations `// Note: bind::<id>` are unique and well-formed

Unsupported patterns are hard errors with `TESSERA_JSX_*`/`TESSERA_REACT_*` codes.

## 5. Tier 2: lowering

- Resolve imports and component references. A package import resolves through the configured
  package roots and compiles through this same pipeline
  ([`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 4).
- Map JSX intrinsics to IR node kinds (`View`, `Text`, `Button`, `Image`, `Path`, `Scroll`,
  `CustomElement`).
- Map props/style/events to IR fields.
- Resolve `bind::<id>` annotations to binding records and required developer members.
- Lower static conditionals/loops to IR condition/loop nodes.
- Preserve source spans for diagnostics and source maps.

The IR is the only input to codegen. Codegen never reads the parser AST.

### 5.1 Custom element lowering

- `<CustomElement element="X" .../>` requires a literal `element`; resolve it against
  `ui/elements.json`.
- Validate props/events against the element schema; reject unknown/missing fields, children,
  and non-literal/dynamic element ids.
- Resolve `shaders`/`pipeline`/`render`/`input`/`test` capabilities from the element manifest;
  validate shader refs against the shader manifest.
- Emit an IR `CustomElement` leaf with `element`, typed props, event bindings, and `uiId`.
- Generate `generated/elements.g.cpp` (compile-time factory registry) and
  `generated/elements.d.ts` (typed JSX props/events).
- No runtime registration, dynamic plugin loading, or TSX parsing at runtime.
- See [`custom-elements-v1.md`](../specs/custom-elements-v1.md).

## 6. IR

See [`ir-v1.md`](../specs/ir-v1.md). Requirements:

- serializable to JSON for snapshots/debugging
- versioned (`irVersion: 1`)
- deterministic ordering (components by path, nodes by source order, bindings by id)
- explicit references and types; no raw JS expressions
- source spans on components, nodes, bindings, and diagnostics

## 7. Codegen

- One generated header `<Component>.g.hpp` per component, declaring
  `<namespace>::gen::<Component>Base<Self>` (ADR-040). It is build output: regenerated wholesale,
  never edited, never committed.
- Header comment: `// ADR-040 generated base: do not edit. Developer code goes in
  <Component>.hpp/.cpp, derived from <Component>Base<Self>.`
- Stable namespace (`<app.namespace>::gen` by default).
- Construct scene nodes, bind styles/props/events, emit state/effect/ref/animated-value members,
  accessors/setters and lifecycle methods into the base.
- Developer logic lives only in the developer-owned `<Component>.hpp/.cpp`, which declares
  `<namespace>::<Component> final : public gen::<Component>Base<<Component>>`. The generator writes
  those files only when they do not exist and never rewrites them; every `bind::<id>` is a required
  member reached through CRTP dispatch.
- `ErrorBoundary` emits a guard around child build/update/effect/event entry points; the
  fallback and `onError` are outside that guard and propagate to the parent/root on failure.
- Assign `ComponentId`/`UiId` deterministically; emit `generated/automation.manifest.json`.
  Node constructors carry `(NodeId, UiId, ComponentId)`; collisions are hard errors.
- Emit `generated/elements.g.cpp` and `generated/elements.d.ts` from `ui/elements.json`;
  `CustomElement` construction goes through the generated factory.
- No timestamps, absolute paths, or random ids.
- Compile with `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang).
- Generated code includes only public Tessera headers and its own generated headers.

## 8. Formatting and binding checks

- `clang-format` is pinned and applied to generated text (ADR-015), so the output is a pure function
  of the IR plus the generator version.
- There is no merge step: the generator owns the base, the developer owns the class (ADR-040).
- An undefined `bind::<id>` is a compile error; the base emits a `static_assert` per binding at the
  top of `build()` with a `TESSERA_CG_MISSING_BINDING` message naming the id, the signature and the
  TSX `file:line`. The generator reports `TESSERA_CG_BINDING_UNUSED` for a marker whose binding left
  the TSX, and offers the missing member's stub text as the fix.
- `--check` compares the generated base only; developer files cannot drift.

## 9. Incremental generation

Hash:

- component source
- relevant `tessera.json` sections
- generator/compiler version
- formatter config
- IR schema version

Unchanged components are skipped. `--force` regenerates everything. `--check` fails if the working
tree differs from generated output. The report lists generated/skipped/warnings.

## 10. Diagnostics

- Codes: `TESSERA_CFG_*`, `TESSERA_JSX_*`, `TESSERA_REACT_*`, `TESSERA_IR_*`, `TESSERA_CG_*`.
- Every diagnostic has severity, code, message, file/line/column, and optional fix.
- Build-time errors fail the build; warnings are summarized and can be treated as errors in CI.
- Runtime never sees compiler diagnostics; they are build artifacts ([`error-model-v1.md`](../specs/error-model-v1.md)).
- Editor and CLI diagnostics over a whole project: `src/compiler/analysis` (`tessera_analysis`) reports every file's parser
  diagnostics (recovery per top-level item) and the findings that need several files (`TESSERA_ANALYSIS_IMPORT_FILE`, `_IMPORT_NAME`,
  `_DUPLICATE_COMPONENT`) as UTF-16 spans, shared by the Wasm analysis worker and native hosts ([studio-services-v1.md](../specs/studio-services-v1.md) section 11).

## 11. C++ codegen (first slice, implemented)

`tessera_codegen` (`src/compiler/codegen/`, links `tessera_ir` only) emits one header-only
`<Component>.g.hpp` per IR component into `<module.name>::gen`, sorted by component name and
byte-identical for the same IR (golden-tested). `src/compiler/codegen/src/component/emit_base.cpp` reshapes
the text of the original emitters into the CRTP template, so the emitters are a text source only and
never an output (ADR-040).

Per component the base carries: one member per `useState`, `useRef`, `useAnimatedValue` and prop (IR
types mapped to `bool`/`int`/`double`/`std::string`/`tessera::ui::Node*`/`std::vector`/
`std::optional`), all `private`; TSX-named accessors (`x()`/`set_x()` per state, `ref_<name>()` per
ref, `<name>()` per prop); `build(tessera::ui::Node& parent)` constructing the static intrinsic tree
with `node::N` order and attaching it with `add_child`; a method per inline handler record (setter
actions assign the state cells); one dispatch thunk per `bind::<id>` with a `static_assert` in
`build()` that the developer class defines the matching member (`TESSERA_CG_MISSING_BINDING`; event
handlers take `const tessera::ui::Event&`, effect/cleanup bindings are `void`).

Expressions: literals (string escaping, float shortest round-trip), `state::`/`prop::`/`ref::`/
`anim::` references as generated fields, `! - +` unary, `== != < <= > >= + - * / && ||` binary (`/`
emits an explicit double cast because IR division is float), `?:`, text templates whose parts are
all text (folded to one string literal), and calls to `min max clamp abs floor ceil round toInt
toFloat`. An IR `array` expression is initializer-only: a state/prop initial with literal elements
is emitted as a braced C++ list (`std::vector<std::string> items_ = {"a", "b"};`), and in any other
expression position it is rejected loudly. Rejected loudly with `TESSERA_CODEGEN_UNSUPPORTED`:
record-field references (`prop::row.x`, `event.value`), `%` (int vs float remainder needs slice
4), text templates with substitutions, `formatNumber`, `env::` references, record-typed fields,
`CustomElement` nodes and `environment` hooks. `length(x)` and string `+` are not (#1250):
`length_of` counts code points or elements, `+` concatenates. `Component`, `VirtualList`/
`VirtualGrid` and `Slot` nodes are emitted by their own paths (see the composition notes).

Scene APIs in use, in documented per-node emission order: `set_element_kind`, `set_element_id`, `set_class_name`,
`set_automation_id`, `set_role`, `set_focus_group` (literal at build time; expression via `apply_state`), `set_aria` (`aria-*` in name order),
event bindings, focusability (`Button`/`TextInput`/`TextArea`), scroll flags (`Scroll.axis`), D9 text (`set_paint_data`),
then children and `add_child`. A literal `role` emits `AriaRole::<canonical>` for an exact canonical spelling, `style::kSymbol<"...">` (collected in the component's `kSymbols` table) for any other bounded role text, and quoted text past the static name cap; a literal `aria-*` emits `AriaKey::<key>` for a known key and quoted custom text (ADR-086 slice 86e), with dynamic values on the string setters. Element metadata is borrowed ([`scene-graph.md`](scene-graph.md) section 5): dynamic
`id`/`className`/`role`/`focusGroup`/`aria-*` go through `apply_state()`; `automationId`/`tag`/`part` stay literal (`TESSERA_CODEGEN_UNSUPPORTED`).
Inline styles use the typed setter seam (ADR-085 slices 6-7): the CLI resolver turns a static literal into `PropertyId::<longhand>` + `ComputedValue` at generation time, a dynamic declaration into
`set_inline_style(PropertyId, value)` (parsed once at the call), and unknown properties or invalid literals fail with the node's source location; table-backed literals emit the typed property setter with
their literal text (parsed once at the call) and custom properties or holes keep `set_inline_style_text`, with the IR-only library goldens staying byte-identical.

**`Path` vector payloads (implemented).** `PaintVectorStyle::asset` names an embedded asset while
the intrinsic carries inline `d`/`viewBox`, so codegen synthesizes an SVG document per `Path` node,
embeds it as a generated bundle and emits `PaintData{kind = Vector}` naming it. Byte form, naming
and rejected forms: [`thorvg-spike/10-paint-integration.md`](thorvg-spike/10-paint-integration.md).

Events: for every `node.events` entry codegen emits an anonymous-namespace adapter
`void event_adapter_<N>_<onName>(void* context, const tessera::ui::Event& event)` that casts the
component context, converts the scene event with the payload-record converter, and calls the
generated handler/binding method; the node then receives
`bind_event(tessera::ui::EventType::<Type>, &adapter, this)`. Payload record â†’ C++ type:
`PointerEvent`â†’`PointerEventInfo`, `ClickEvent`â†’`ClickEvent`, `KeyEvent`â†’`KeyEventInfo`,
`FocusEvent`â†’`FocusEventInfo`, `TextChangeEvent`â†’`TextChangeEvent` (`TextSubmitEvent` is an alias),
`TextSelection`â†’`TextSelection`, `CompositionEvent`â†’`CompositionEvent`,
`ScrollEvent`â†’`ScrollEventInfo`, `WheelEvent`â†’`WheelEventInfo`, `GestureEvent`â†’`GestureEventInfo`, `ErrorInfo`â†’`ErrorInfo`. JSX event â†’ `EventType`: `onClick` â†’
`Click` (synthesized, see [`click-synthesis.md`](click-synthesis.md)); `onPointerDown/Up/Move/Over/Out/Enter/Leave` â†’ the same
scene type; `onKeyDown/onKeyUp` â†’ `KeyDown/KeyUp`; `onWheel` â†’ `Wheel`; `onTap/DoubleTap/Drag/Swipe/Pinch/Rotate` and their `on...Capture` forms bind `Tap/DoubleTap/Drag/Swipe/Pinch/Rotate` (`bind_capture_event` for capture); `onFocus/Blur` â†’ `Focus/Blur`;
`onChange/onSubmit` â†’ `EditText`; any other event name is rejected with
`TESSERA_CODEGEN_UNSUPPORTED`. Bindings are read-only; ordinary bindings run at the Target phase after the
node's own listener and before bubbling, capture bindings before the listener ([`scene-graph.md`](scene-graph.md) section 6).

Refs and lifecycle: after the target node is created (before it is attached), `build()` assigns
`this->ref_<name>_ = node_N.get()`, so every `useRef` points at its IR target. Each `useEffect`
gets `tessera::ui::EffectState` (`component_lifecycle.hpp`) plus a generated `dep_hash_<i>()` FNV-1a
over its dependency members (state/prop/animated values; no allocation). The generated
`mount()` calls `update_effects()`, which invokes `effect_needs_run()` (false while active with the
same deps hash) and runs the cleanup region before rerunning when the hash changed;
`unmount()` runs cleanups in reverse declaration order and clears `active`. The effect bodies and
cleanups are the developer class members `bind::<id>` and `bind::<id>_cleanup`, reached through the
generated dispatch thunk. `useAnimatedValue` remains a plain field: `ui::AnimationRuntime` is
target/name keyed (`start`/`pause_target`/`tick`) and has no per-value controller API to hand a
generated field to — the exact gap for a later animation slice.

Interpolation and update path: text expressions (templates with substitutions, plain references,
conditionals and numeric/binary/call expressions with a printable C++ type) are emitted as a
generated `apply_state()`: it hashes each interpolated value with the shared FNV-1a helpers and only
when a hash differs rebuilds the string, stores it in `text_node_N_value_`, and calls
`set_paint_data(PaintData{...})` — so the node marks `Paint|Render` only, never `Layout`. `build()`
stores each interpolated node's pointer and ends with `apply_state()`. Scheduled updates (issue #5):
each component owns a `tessera::ui::UpdateTicket`, `attach_scheduler()`/`detach_scheduler()` (owned
instances attach after their owner, so a parent flushes first), `schedule_update()` and one
`set_<state>(value)` per `useState` cell that assigns and schedules only when the value changed. The host's `UpdateScheduler`
(`ui/scene/update_scheduler.hpp`) runs `update()` = `update_effects(); apply_state();` once per
flush; `FramePipeline::tick` flushes it first and wakes the loop on the dirty edge. Setters stay
cheap (no effects inside a setter) and repeated setters batch into one update; a setter chain is
bounded by a pass budget. Setters are UI-thread only (debug-asserted): other threads post a
completion and set state in its callback. `update()` stays public for headless tests. `snapshot_state()` (issue #7) returns a `tessera::ui::StateSnapshot`: every `useState` and `useAnimatedValue` cell as a `StateCell` named by its IR id (`state::count`, `anim::fade`), in declaration order, with `bool`, `int`, `float`, string and list-of-scalar values (`ui/scene/state_snapshot.hpp`; a node reference or optional is left out). It is a copy for tests and the preview-parity check, not for the frame path. A node with `onSizeChange` gets a `LayoutObservation` member, a thunk converting `SizeChange` to `SizeChangeEvent`, and `attach_layout_observers()`/`detach_layout_observers()` (instances forward in mount order; only observing components get them; [layout-observation.md](layout-observation.md) section 6.2). Unchanged values allocate nothing (hash path only); a changed value builds one bounded
string and one `PaintData` copy. Templates with substitutions can appear directly or inside a text
conditional (`{count === 0 ? "Counter" : `Count: ${count}`}`), which emits branching hash/append
statements rather than a temporary string. Formatting: `true`/`false`, decimal integers, shortest
round-trip doubles via `std::to_chars`, strings verbatim; text is a paint payload, never a layout
input. Controlled `TextInput`/`TextArea` fields are generated too: the component owns an
`EditController`, a `TextInputRuntime` and a `TextChangeBinding` per field; `build()` attaches the
runtime, binds the six source input events plus the typed `TextChange` binding, and the seeded
`value`/`defaultValue` is painted (literal inline, interpolation through `apply_state`). An inline
`onChange={setName}` setter becomes `state_name_ = std::string(e.value); apply_state();`; a
controlled `onChange` that does not bind a `TextChangeEvent` payload is rejected loudly. Whenever
the controlled value changes, `apply_state()` updates `PaintData` and syncs the editor buffer only
when its text differs (external state edits; a typing commit already matches the buffer). Dynamic
element metadata (`id`, `className`, `role`, `focusGroup`, `aria-*`) is interpolated the same way:
the generated component owns the current string (node metadata stays a borrowed view), hash-compares
it, and only on change moves the old buffer out, assigns the new value, calls the node setter
(`set_element_id`/`set_class_name`/`set_role`/`set_focus_group`/`set_aria`) and explicitly marks
`Dirty::Style` for `id`/`className` (SSO in-place updates can make the no-op compare skip it). A
dynamic `focusGroup` maps `"horizontal"`/`"vertical"`/`"grid"` to the scene enum and anything else to
`"both"` (preview same); `automationId` stays literal-only; other dynamic intrinsic props and inline style remain gaps.

**Remaining gaps:** a per-value animation controller for `useAnimatedValue` hand-off; dynamic
`automationId` and dynamic non-metadata intrinsic props; sample `automationId` emission (numeric
`automationId` is emitted when the IR has it).

**Component composition and the static `Children` slot (implemented).** A `Component` node emits a
generated *host* node (element kind `"Component"`, one `NodeId` like any other node) plus one member
of the referenced component's generated struct (`Card child_2_;`), and the caller's header includes
the referenced component's header. The instance is never inlined: it owns its state, effects, refs
and event bindings, and the caller drives its lifecycle (`child_N_.mount()` / `.update()` /
`.unmount()`, child-first on unmount). Slot content (ir-v1.md section 3.4) is built by the *caller*
into a local `slot_N` vector with the caller's own code, so its text interpolation and event
bindings stay in the caller's file; the callee receives it through a generated
`build(parent, slot)` overload (one-argument `build(parent)` delegates with an empty vector) and
attaches it in source order at its `Slot` node. An empty child list is a valid instantiation and
renders nothing at the Slot. `Slot` and `Component` nodes still take their pre-order ordinal (the
Slot consumes one, nothing is created for it), so generated node ids, dynamic text and damage
tracking stay aligned with the collectors. A conditional instance keeps its instance (and its state across toggles, a documented divergence from React's destroy-on-false, ADR-080) in a branch
slot, a list template owns one instance per item, and a conditional inside a list item is per-item
presence state: the model is [`compiler-node-state.md`](compiler-node-state.md). Deferred loudly with
`TESSERA_CODEGEN_UNSUPPORTED`: slot children of an instance inside a template, and a conditional list
node as a *direct* child of a Component node (its insertion parent would be a callee tree position
the caller does not know). Props and callback props are passed (see the next paragraph). The goldens
`tests/golden/codegen/{Card,CardPage}.g.hpp` are generated from hand-built IR by
`codegen_composition_tests --write`; the developer classes are hand-written under
`tests/unit/codegen_base/fixtures`, and `codegen_composition_runtime_tests` asserts the attached
tree, the slot order and the lifecycle wiring.

**Component props and callback props (implemented).** A `Component` node's attributes are passed to
the declared prop records of the referenced component (`emit_props.cpp`). For every prop the target
declares, codegen resolves the node's value (in declared order, so the generated assignments do not
depend on attribute source order) and emits `this->child_N_.prop_<name>_ = <value>;` into a
generated `apply_props()`; a list-typed prop takes an array literal or an expression, and only
literals are type-checked here (expression typing is slice 4). The caller's `build()` calls
`apply_props()` before any child `build()`, so the callee builds against its props, and
`apply_state()` calls it again: the caller's `update()` (props, own state, then child updates)
propagates changed caller state into the instance before the child repaints.

A record-typed prop (its IR type names a scene payload record) is a callback prop, not a value: it
is lowered into the node's `events` map (never `props`) and codegen binds
`std::function<void(const <Record>&)>` with a lambda that calls the caller's handler or binding
region. The referenced handler must take exactly one parameter of the declared payload record, so
the callback carries the value. A component's `children` remain the static slot, never a prop.

Diagnostics, all `TESSERA_CODEGEN_UNSUPPORTED` with the prop and component named: an unknown prop
(`component \`X\` has no prop \`y\``), a callback prop passed as a value, a value prop bound as an
event, a literal of the wrong type, `children` as a value, and a callback whose handler takes a
different payload record. No prop path is intrinsic-specific.

**Library components (implemented, `Field` and `Form`).** `import { Field, Form } from "tessera-ui"`
adds ordinary component references and the module receives each IR declaration, generated at build
time from `packages/tessera-ui/*.tsx` (contract in [`component-library.md`](component-library.md)
section 3.5); a project component of the same name wins. Import rules: `jsx-subset-v1.md` section 4.
`Field` declares the prop records of
[`forms-and-validation-v1.md`](../specs/forms-and-validation-v1.md) section 5.1 (including the
record-typed `onValidate`), places its own label/value/error text and its `Slot`, and rides the
ordinary component path (`Component` node kind, asserted by `forms_lowering`): the caller's widget
rides the Children slot, and `required`/`validators` reach it as prop data only (no rule code).

`Form` (section 5.2) declares `initial` (`list<string>` of `name=value` seeds), the payload-free
callback props `validate`/`onSubmit` (IR type `callback`, generated `std::function<void()>`) and the
static `children` slot. A non-`on` attribute whose value names a declared handler is a callback
prop, so the documented `validate={validate}` lowers without a prop-type table. The generated
`Form` struct stays presentational (its container `View` plus the Slot); the **binding** is emitted
in the caller that owns the instance, because the `Field` instances are caller-owned slot content
(`form_binding.cpp`, `emit_forms.cpp`):

- one `tessera::ui::forms::FormConfig` plus a lazily emplaced
  `std::optional<tessera::ui::forms::Form>` controller per Form instance (the library's
  `FormController` model; a host may set the config, e.g. a `CompletionQueue`, before first use),
  with a `SubmitResult`/report pair and a `FocusManager*`;
- `seed_form_<n>()` reads the `initial` prop, creates every tree-declared Field even when `initial`
  omits it, maps controller `FieldId`s to the generated Field members, and encodes
  `required`/`minLength:N`/`maxLength:N`/`pattern:GLOB` as `SyncRule` data (`add_rule()`); the
  library evaluates it. Dynamic `initial`/`required`/`validators`, unknown rules, duplicate field
  names and nested Forms are rejected loudly;
- `apply_form_fields_<n>()` resolves each Field's `value`/`error`/`errors` from the controller by
  `name` and copies only when a string changed; an explicit `value`/`defaultValue`/`error`/`errors`
  on a form-bound Field is a codegen error (the controller owns those props inside a Form), so
  there is no silent precedence;
- a form-bound Field whose slot root is a `TextInput`/`TextArea` binds a generated `TextChange`
  adapter that invokes `onValidate` and calls the controller's `set_value()`; the widget cannot own
  `value`/`defaultValue` or bind its own `onChange` inside a Form;
- `submit_form_<n>()` returns the controller's `SubmitResult`: `Ok` invokes the `onSubmit` callback
  prop, `Pending` returns without blocking (async validation stays on the controller's queue), and
  `Invalid` reports the first invalid Field's name and focuses its widget through the
  `FocusManager`. `validate_form_<n>()` runs `validate_all()`, invokes the `validate` callback prop
  and refreshes the Fields. Both fail paths are deterministic and allocation-free when nothing
  changed. Enter in a form-bound single-line widget submits the same way (#1140 item 2).

`apply_props()` now guards every assignment: a printable scalar or `list<T>` value prop computes
the same allocation-free FNV-1a hash `apply_state()` uses and only assigns/copies when it changed
(a list from state is hashed element-wise), and a callback prop is bound once behind a flag.
Goldens `tests/golden/codegen/{Field,Form,FieldPage,FormPage}.*` come from `forms_codegen_tests
--write`; the runtime proof `forms_codegen_runtime` builds a form with two Fields, scripts an edit,
submits invalid/valid/async forms and asserts focus-first-invalid with no GPU.

| Component-path concern | Emitter |
|---|---|
| `Component` host node, slot content, instance `build()` call | `emit_composition.cpp` |
| declared value props and callback props (`apply_props()`, hash guards) | `emit_props.cpp` |
| instance struct member, declared prop fields, lifecycle calls | `emit_header.cpp`, `emit_lifecycle.cpp` |
| prop interpolation inside the callee | `interpolation.cpp`, `value_ops.cpp` |
| library component IR (`Field`, `Form`) and `"tessera"` import resolution | `lowering/library_components.cpp`, `lowering/module_lowering.cpp` |
| form-state binding (controller, Field resolution, submit/focus) | `form_binding.cpp`, `emit_forms.cpp` |

**Dynamic child sets: conditional branches and keyed lists (implemented).** Lowering emits a
conditional child as a *sibling* node carrying `condition`, so codegen builds every branch subtree
once in `build()` into an ownership slot (`std::unique_ptr<tessera::ui::Node> branch_N_owned_`) and
attaches it on demand. `apply_state()` first calls one generated `apply_children_<p>()` per parent
with dynamic children. That walk keeps a running `position` in IR child order: a static child
advances it, a present conditional branch advances it after `insert_child(position, ...)`, and a
list advances it by its item count. A branch therefore lands at its source position without
rebuilding the trailing siblings. Each branch keeps an FNV-1a hash of its condition plus the last
presence flag, so an unchanged condition and presence touch no node API and mark nothing dirty; a
change attaches/detaches through `insert_child`/`remove_child`, which mark the parent
`Layout|Paint|Render` (the child set changed) and never `Style`. A detached branch stays alive in
its slot (no re-allocation when it reappears) and keeps its stable `node::N` id. Nested conditionals
are supported. Damage contract: a detached branch's own bounds are not individually damaged because
`DamageTracker` never sees a detached node, but the shared parent is marked `Layout|Paint|Render`, so
the tracker damages its previous *and* current bounds, which contain the vacated in-flow branch. The
residual un-damaged case is a branch that overflows its parent's box (deferred; a full-target redraw
covers it). A conditional inside a list template is supported: the item record owns the branch slots
([`compiler-node-state.md`](compiler-node-state.md) section 4). An eligible conditional component instance is built on its first show (`mark_lazy_branches`, ADR-087 slice 6): its host node, build and prop pushes live in `build_branch_<n>()`, called by `apply_children_<p>()` when the condition first holds; a direct slot-content branch of a caller outside a list-item template is eligible the same way and attaches inside the callee's Slot parent; `mount="eager"` builds it with its owner and `mount="idle"` also builds it from the owner's idle hook. A `lazy` binding (`lazy(() => import(...))`, ADR-121) is a commitment to that path: `lazy` is lazy initialization, never code loading, `<Route>` elements are conditional branches and follow the same rule, and an ineligible `lazy` instance is `TESSERA_LAZY_INELIGIBLE` with its reason instead of a silent eager build ([`compiler-node-state.md`](compiler-node-state.md) section 2.1).
A list template (a node carrying `loop` + `key`) generates a growable item table
(`std::vector`, sized to the source; there is no item cap): `Item_<n>` per slot (item subtree root
plus its interpolated text pointers and dynamic element metadata), the key strings, per-item content
hashes, `count` and `order_hash`. `apply_list_<n>(parent, at)` hashes the key list first (no
allocation, formatting or node access when unchanged) and only on a changed hash detaches the
current items, matches new keys against the previous key strings, reuses a matched node (with its
text pointers and content hash), builds one node for a new key via
`build_item_<n>(item, index, out)`, re-inserts everything in order with `insert_child`, and clears the
stale slots. The per-item content pass `apply_item_<n>(slot, item, index)` hash-compares the item's
interpolated values and repaints only changed items through `PaintData` (`Paint|Render` only). Item
node ids are the template's pre-order id plus `index * kItemIdStride`, where `kItemIdStride` is one
past the component's last pre-order id, so every generated instance has a unique `NodeId` for damage
tracking and automation. The loop source is a `state::`/`prop::` reference with a declared `list<T>`,
**or** a `listFilter`/`listSlice`/`listSort`/`listMap`/`listConcat`/`unique` derivation of one, or `mapKeys` of a map
(issue #830, ADR-132, issue #1533): a derived source keeps or names its element type and is cached in `list_<n>_src_`, recomputed only when a source cell is dirty
(`ListSource` mask, ADR-056). Element types are the printable primitives (`bool`, `int`, `float`,
`length`, `string`, `color`); the key must read the loop item or index. Two live items sharing a key
are reported once through `ui::g_list_key_diagnostic_hook` (debug/headless), and the later key is
made unique by position so both render. Dynamic per-item element metadata (`className`, `id`,
`role`, `focusGroup`, `aria-*`, inline `style`) is supported (issue #1240): the item record owns the current value
and its hash guard, and `apply_item_<n>()` re-applies only a changed value to the realized row, so a
selected row's class costs no per-frame allocation and no relayout of other rows. Rejected with
`TESSERA_CODEGEN_UNSUPPORTED`: record element types, nested list templates, a derived virtual item-template
source, `TextInput`/`TextArea`/`useRef` inside a template, and a source without a `list<T>` type. A
component instance inside a template is supported (one per item, [`compiler-node-state.md`](compiler-node-state.md)
section 3); a list in its slot is retained per item (#1191, section 6.1 there; derived/windowed rejected by name); longer sources truncate.

**Virtualized collections (implemented).** A `VirtualList`/`VirtualGrid` node is a fixed container
node (element kind `VirtualList`/`VirtualGrid`) plus one *static item template* (ir-v1.md section
3.5) that is **not** a child and is never built by `build()`. Lowering turns the collection's single
`.map` child into `itemTemplate` (the callback element with its `loop` and `key`); when the element
names neither `itemSize` nor `estimateSize`, lowering records the 32 px `estimateSize` estimate of
virtualization-v1.md section 4. The geometry props belong to the collection, not to scene-node
metadata. Codegen emits:

- generated geometry members on the component struct (`virtual_<collection>_item_size_`/
  `estimate_size_`/`overscan_`/`gap_`, plus `row_height_`/`columns_`/`column_width_` for a grid).
  `itemSize`/`estimateSize`/`gap`/`rowHeight` accept a number literal **or** a numeric state/prop
  reference (a mutable member holding the last seeded value, re-evaluated by
  `update_virtual_geometry_<n>()`, below); `overscan` (default 200), `orientation`, `columns` and
  `columnWidth` accept a literal **or** a component prop reference refreshed at sync time.
  The effective estimate is `estimateSize`, else the grid `rowHeight` / list `itemSize`, else 32 px;
  `gap` defaults to 0;
- a growable realized-window table (`std::vector`, sized to the applied range) with the keyed-list
  item struct (`Item_<template>`: root pointer, id slot, text pointers) and the same
  `build_item_<template>` / `apply_item_<template>` pair as an eager list;
- `apply_virtual_<collection>(first, last)`: the host passes the half-open realized range it
  computed with `tessera::ui::virtualization::ItemGeometry` (the runtime owns prefix sums, estimates,
  refinement and scroll anchoring — codegen does not reimplement geometry). The method clamps the
  range to the data source only, hashes the window's keys first
  (unchanged window â‡’ no allocation, no node access), detaches the current window, reconciles it by
  key (a surviving key reuses its subtree and content hash), builds new items with their **absolute
  item index** as the NodeId slot (`template id + index * kItemIdStride`, stable across scrolls; a
  spare slot past the source when a row moved by an edit still holds it, so ids stay unique), then runs the hash-compared per-item content pass.

**Generated scroll wiring (implemented).** Each virtual collection also emits
`scroll_virtual_<collection>(float& scroll_offset, float viewport_extent)`. The component owns one
`tessera::ui::virtualization::ItemGeometry` (initial capacity `kMaxGeneratedVirtualGeometryItems = 4096`, doubled on demand up to `kMaxGeneratedVirtualGeometryGrowth = 1048576`).
One call syncs the count from the loop source, runs the re-seed path, forwards each realized item's
laid-out main-axis extent through `refine_measure` (a grid maps a cell to its row, keeping the row
maximum; zero means "not laid out" and is ignored), re-anchors `scroll_offset` **in place** when the
measure lands before the item at the viewport start, realizes the overscanned window, then
dispatches the events. `onScroll` receives the scene `ScrollEventInfo` payload when its handler
takes a parameter and a default `Event` otherwise. The host drives it (`sync_virtual_lists()`, #1218).
**Dynamic geometry (implemented).** `update_virtual_geometry_<collection>(float& scroll, float
viewport)` is the re-seed path; `scroll_virtual_<n>` runs it first, a host may call it directly.
It re-evaluates the inputs, hashes them with the shared FNV-1a helpers (one pass, no allocation) and
returns early on an unchanged hash, so a per-frame call seeds once per change
(`virtual_<n>_geometry_seeds_` counts the seeds); the path is allocation-free and deterministic. On
a change:

- an `estimateSize`/`gap` change **keeps** every measurement (`ItemGeometry::reseed`: an estimate
  only describes unmeasured items, and a gap moves offsets, not sizes);
- a change to a declared fixed extent that seeds the estimate (`itemSize`/`rowHeight` with no
  `estimateSize` overriding it) **drops** all measurements, because it describes every item; an
  overridden fixed extent is informational and never drops one;
- the item at the viewport start keeps its viewport-relative position: `reanchor_scroll` with the
  old/new prefix sums (`refined_index` 0 = "everything before the anchor"), clamped to
  `[0, total - viewport]`; the data source is untouched, so its key survives;
- `onEndReached`'s edge/throttle members are left alone: no fire, no reset (a moved end may re-arm).

`onEndReached` is edge-triggered and distance-throttled (200 px, `kVirtualEndReachedThrottlePx`):
one fire per end-zone entry, no re-fire while staying there, a suppressed re-entry counted. It is
distance-based, so no wall clock is involved; `virtual_<n>_end_armed_`/`_end_fire_offset_`/
`_end_fires_`/`_end_throttled_` hold the state. Per call: re-seed, measure/refine, re-anchor, apply,
`onScroll`, `onEndReached`.

The scene now has `EventType::Scroll` (applied delta plus `ScrollEventInfo`), but a generated
virtual collection still drives scrolling through that host entry point: the host owns the offset
and calls the method from its scroll handling; mapping a generated `onScroll` to the scene event is
the next slice. Rejected loudly: a non-`ScrollEvent` payload, a multi-parameter handler, an
`onEndReached` payload, a return value, and a grid event without a `columns` count. A source past
the geometry cap returns false; `columnWidth` grids stay host-driven through `apply_virtual_<n>`.

The goldens `tests/golden/codegen/VirtualDemo.*` come from `codegen_virtual_tests --write`; the
build compiles them as `tessera_codegen_virtual_sample`. `codegen_virtual_runtime` scripts a scroll
through the real `ItemGeometry` (realized range, NodeId slots, keyed reuse, dirty domains) and
`codegen_virtual_scroll` drives the generated entry point (range parity with an independent
geometry, measure refinement and re-anchor, the throttle, the grid row window, the cap refusal).
`codegen_virtual_geometry` pins the re-seed emission and the rejection matrix, and
`codegen_virtual_geometry_runtime` executes a state/prop-driven change: one seed per change, the
measurement rule above, the preserved anchor, the clamp and the untouched `onEndReached` state.
Deferred loudly: a scene `Scroll` event binding, a time-based throttle, a virtual collection inside
an eager list template, and the forms already deferred inside any template.

Regeneration CLI (`tools/codegen/`, executable `tessera_codegen`): `.tsx` in, `--out DIR`
plus `--check`/`--write` (default), `--namespace`, `--verbose`; runs parser → analysis → lowering →
IR validation → codegen, first-error-only with `file:line:column`, exit 0/1/2. The generated base is
rewritten wholesale and only when the bytes differ, so a no-op run leaves bytes and mtime untouched;
developer `<Component>.hpp/.cpp` files are scaffolded once and never rewritten; `--check` reports
drift of the generated base and writes nothing. Slice 10 identity diagnostics (`componentId`/`uiId`/
`automationId` missing) are the only IR diagnostics the CLI filters, and only when there is no salt (`--salt`, or
`app.namespace` of a `tessera.json` at the root or above the input): with a salt it runs `assign_identity` (`src/compiler/ids/`, test `ir_ids`) and the IR must validate fully. `samples/compiler-demo/` proves the flow end to end: `Demo.tsx` +
the committed developer class `samples/compiler-demo/Demo.hpp` and `Demo.cpp`, with the base
generated into the build tree and the pair compiled as `tessera_compiler_demo` under
warnings-as-errors; `codegen_cli_tests` asserts idempotent runs, the mtime no-op, that a developer
file is never rewritten, and the `TESSERA_CG_MISSING_BINDING`/`TESSERA_CG_BINDING_UNUSED` reports.
`Demo.tsx` also carries a conditional child (`{count > 0 && <Text>Positive</Text>}`), so the CLI
sample exercises branch emission end to end; a keyed list is authorable from `.tsx` with literal
elements (see Deferred).

**Generated-UI integration demo (headless, implemented):**
`tests/integration/generated_ui_tests.cpp` instantiates the developer class `demo::Demo`, builds it
into a scene, lays it out with the old engine, paints with `paint_scene` through the deterministic CPU canvas
(`CpuPaintSink`), dispatches synthetic pointer/text input, and compares committed CPU goldens
(`tests/golden/baseline/generated_ui/{before,after,editing}.png`, tolerance 0). It asserts that the
generated `Button` `PointerUp` binding reaches the developer class and increments the state cell, the
W3C capture/target/bubble route, the `Paint|Render` dirty domains (never `Layout`) for the repaint,
byte-identical repeat renders, and that the `{count > 0 && <Text>Positive</Text>}` branch is built
once, starts detached, attaches at source position after the click and is laid out by a second
reflow before the after frame. Run it with `ctest -R generated_ui`; regenerate the goldens with
`generated_ui_tests --write <font.ttf> tests/golden/baseline/generated_ui`. Registered from
`tests/unit/CMakeLists.txt` (the root CMakeLists does not add `tests/integration`); the repaint runs
through the generated `apply_state()`/`update()` (click -> `Count: 1`, EditText -> `Name: Ada`).
The editable-field frame is the text-editing integration: the demo focuses the generated
`TextInput`, runs a scripted edit sequence through `tessera_text_edit` (typing, Home/End/arrows,
Shift-selection, select-all, delete-selection), and publishes the controller's caret and half-open
selection byte range into `PaintData::decoration` (the text value itself is also published by the
demo - see the gap below). Paint consumes only byte offsets and resolves them into line-box
rectangles; the demo asserts the caret/selection rects are inside the input's content box, that the
caret sits at the right edge of the selection, that a later caret is to the right of an earlier one,
and that deleting the selection removes the highlight and collapses the caret. All frames are
painted with `FontPaintTextMetrics` (real face metrics + HarfBuzz advances), so decoration geometry
matches the CPU glyph renderer; `editing.png` covers text + selection highlight + caret.
**Controlled text input contract (implemented):** the generated `TextInput`/`TextArea` have
controlled `value`/`onChange` wiring (`emit_controlled.cpp`, `emit_events.cpp`); the summary of what
is generated is in the controlled-field paragraph above. This section records the contract those
emitters follow:

- **Event record** `TextChangeEvent` (`event_payloads.hpp`; IR/schema record of the same name,
  primary member `value`): `value`/`target_value` are the new full UTF-8 text (borrowed for the
  dispatch), `selection_start`/`selection_end` the selection range in **half-open UTF-8 byte
  offsets** (what `PaintData::TextDecoration` consumes); the schema `TextSelection` row currently
  says grapheme offsets and must be aligned in the same slice.
- **Generated member** `void on_change(const tessera::ui::TextChangeEvent& event)` with an
  `EventType::EditText` adapter (plus the runtime edit-controller commit for key edits) replacing
  the generic `Event` binding; inline `onChange={setName}` assigns `state_name_` and calls
  `apply_state()`.
- **Timing**: once per committed edit (EditText commit, key-driven edit or composition commit),
  never for preedit `CompositionUpdate`s or key repeats.
- **Value feed**: lowering seeds `PaintData::text` from the `value`/`defaultValue` prop;
  `apply_state()` writes `state_<name>_` back into the TextInput's `PaintData::text` (controlled
  value), marking `Paint|Render` and never `Layout` for same-box text. The caret/selection stay
  runtime edit-controller state and are published as `PaintData::decoration`, not generated state.
Remaining demo-documented gaps: the sample emits no `automationId`, so nodes are resolved by
element kind; paint emits no caret for an empty text run (empty text paints no decoration), so an empty
focused field has no visible caret until the paint pass grows an empty-run caret.

Deferred: dynamic list elements and record element types (templates generate printable primitives
only), a scene `Scroll` event binding for the collection events (the generated `sync_virtual_lists()`
calls `scroll_virtual_<n>` today; item-template events are wired), a value expression on a component prop beyond one
payload-record callback parameter, a `style` prop or dynamic prop names on a component (component
nodes carry props, not style), reusing computed styles, multi-file watch mode, cross-module
incremental generation, and single-node incremental regeneration. Form-binding deferrals are listed
in [`forms-and-validation-v1.md`](../specs/forms-and-validation-v1.md) section 5.2 (typed generated
values, dynamic/object-literal `initial`, dynamic rules, widget wrappers). Goldens live in
`tests/golden/codegen/`; update them deliberately with the owning test's `--write` and rebuild: the
build compiles the generated samples, so they are never hand-maintained. Service access (`useService<T>()`,
AF5, #177) adds `ir::Component::services` and a generated `service<T>()` surface; see [`services/service-injection.md`](services/service-injection.md#115-useservice-what-codegen-emits-af5-issue-177) section 11.5.

## 11. Testing

- Parser and Tier 1 fixtures: valid/invalid JSX/TSX, imports, escapes, hook order, unsupported
  hooks/context/suspense, dynamic components.
- Custom elements: unknown/literal element, prop/event schema, leaf rule, shader refs, registry.
- IR snapshots (stable JSON) and codegen goldens (generated `<Component>.g.hpp` after formatting).
- Compile tests: generated base plus developer class builds; compile-fail tests for a missing member
  and a wrong signature, plus the unused-marker report.

## 12. Open questions

- The open questions in [`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 18 (the built-in hook
  manifest format is in its section 7.1).
- Source maps to TSX: `#line` answers line granularity ([`compiler-diagnostics-v1.md`](../specs/compiler-diagnostics-v1.md) section 9, issue #78); columns open.
- Incremental codegen at the node level vs component level; how much static analysis for effect
  dependencies; migration tooling for binding renames (see
  [`developer-workflow.md`](../guides/developer-workflow.md) section 2).
