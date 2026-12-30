# Forms and validation v1

Status: core model implemented (task-78: bounded field registry, synchronous rule matrix, async
validator seam, submit gating) and the compiler path implemented (task-90: `Field` resolves as a
library component and its props are emitted through the ordinary component path; task-103: `Form`
resolves as the second library component and codegen emits its form-state binding; widgets/a11y
wiring still proposed; ADR-107 adds the zod import, FieldArray and FormSession of section 10). Big Steps C and F, defined in [AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step), section "Big
Steps"). Decision:
[ADR-029](../../decisions/ADR-029-interaction-completeness.md) (interaction completeness: text
editing, scrolling, overlays, forms). Companion to
[`text-editing-v1.md`](text-editing-v1.md), [`i18n-v1.md`](i18n-v1.md),
[`accessibility-v1.md`](accessibility-v1.md), and [`async-data-v1.md`](async-data-v1.md).

Forms are state + validation + focus + accessibility, not a collection of ad-hoc widgets.

## 1. Model

```cpp
struct FieldState<T> {
    T value;
    T initial;
    bool dirty;
    bool touched;
    bool disabled;
    bool read_only;
    std::vector<Issue> issues;   // error/warning
    bool validating;
};

struct FormState {
    bool submitting;
    bool submitted;
    bool valid;
    std::uint64_t submit_epoch;
};
```

- A form owns field state by stable field id; order is declaration order.
- Values are typed/serializable; no arbitrary objects/functions in state.
- `dirty` = value differs from initial; `touched` = user interacted/blurred.
- An epoch is a counter that identifies the current value or submit attempt; a validation or
  submit result carrying an older epoch is stale and is discarded (see section 2 and
  section 8.1).
- `valid` = no blocking errors after validation settles.
- Server/async errors map to fields or form-level issues.

## 2. Validation

- Synchronous validators: `required`, length, range, pattern, custom pure function.
- Asynchronous validators: cancellable, debounced, deduplicated by field + value epoch.
- Cross-field validators receive immutable values; no mutation during validation.
- Validation order is deterministic; stale async results are discarded by epoch.
- Errors are values with stable code/message key, severity, and optional field path.
- Validation does not throw; user-facing messages are localized (see [`i18n-v1.md`](i18n-v1.md)).
- Validate on change/blur/submit is explicit; default: blur + submit, not every keystroke for
  async.

## 3. Submit and reset

- Submit validates all fields, focuses the first invalid field, and announces an error summary.
- Submit is disabled while submitting; double-submit is deduped by epoch.
- Cancel/abort cancels in-flight validation/submission; no callback after teardown.
- Reset restores initial values/selection/errors and clears touched/dirty (opt-in).
- External value changes can reset or merge; policy is explicit per field.
- Autosave drafts are opt-in; see [`state-restoration-v1.md`](state-restoration-v1.md).

## 4. Field integration

- `TextInput`/`TextArea`, checkbox/radio/switch, select, slider, custom elements.
- Field wrapper provides label, help, error, required marker, and accessibility semantics (ARIA-style label/description/error
  relations; see [`accessibility-v1.md`](accessibility-v1.md)).
- Label/description/error ids are linked for accessibility; errors are announced.
- `autofill` hints are per field; passwords never autofill into non-secure fields.
- Disabled/read-only fields are not submitted unless explicitly included.
- Conditional fields are declarative; hidden fields keep or clear state (the choice is not specified here).

## 5. JSX shape

```tsx
<Form
  initial={{ email: "", age: 0 }}
  validate={validate}
  onSubmit={submit}
>
  <Field name="email" label="Email" required>
    <TextInput inputMode="email" autofill="email" />
  </Field>
  <Field name="age" label="Age">
    <TextInput inputMode="numeric" />
  </Field>
</Form>
```

- `Form`/`Field` are library components, not new intrinsic nodes (built-in JSX element types
  known to the compiler; see [`component-model-v1.md`](component-model-v1.md)); `TextInput`/
  `TextArea` are intrinsics.
- `validate` is a static binding/pure handler, not arbitrary JS at runtime.
- Values/errors are inspectable for tests and state restoration.
- No context/suspense dependency; field state is explicit in generated C++.

### 5.1 Field prop records (implemented)

`Field` is declared once as ordinary IR data (`src/compiler/lowering/src/library_components.cpp`)
and imported from `"tessera"`. Lowering emits a `Component` node that names `comp::Field`; there is
no intrinsic element and no Field-specific emitter, so the usage takes the same codegen path as any
project component (`docs/design/compiler.md` section 11). The documented prop records are:

| Prop | IR type | Default | Notes |
|---|---|---|---|
| `name` | `string` | `""` | Stable field path inside the form |
| `label` | `string` | `""` | Programmatic label (the library renders it) |
| `value` | `string` | `""` | Controlled value, usually an expression over form state |
| `defaultValue` | `string` | `""` | Uncontrolled initial value |
| `required` | `bool` | `false` | Required marker and submit gate input |
| `validators` | `list<string>` | `[]` | Rule ids/parameters as data; the library evaluates them |
| `onValidate` | `TextChangeEvent` (record) | none | Callback prop: bound through the node's events, not a value |
| `error` | `string` | `""` | Visible error message |
| `errors` | `list<string>` | `[]` | Visible error list |
| `children` | `children` | none | The static Children slot for the wrapped widget |

- A value prop assigns the instance's generated prop member before the instance's `build()` runs;
  `apply_props()` re-assigns them from the caller's state on every update, then the caller's
  `update()` drives the instance's `update()`, which repaints its interpolated label/value/error.
- A record-typed prop is a callback prop. `onValidate={handler}` is lowered into the node's
  `events` map and codegen binds `std::function<void(const TextChangeEvent&)>`. The handler must
  take exactly the declared payload record (one parameter), so the callback carries the field value.
- Unknown prop names, a value passed for a callback prop (or a callback bound for a value prop), a
  literal of the wrong type, and a handler with the wrong payload are codegen errors carrying the
  prop name and the component, exactly like any other component prop.
- Validation is not generated: `required`/`validators` reach `Field` only as prop data, and the
  `FormController`/rule engine (`src/ui/forms/`) evaluates them. `forms_codegen_tests` asserts the
  generated library translation unit contains no rule evaluation and the caller carries the rule
  string only as a prop record.
- Children ride the static `Children` slot (`ir-v1.md` section 3.4): one widget position, built by
  the caller and attached by `Field` at its Slot.
- Tests: `forms_lowering` (import resolution, `Component` IR node kind, prop-record mapping,
  slot, determinism), `forms_codegen` (prop/callback matrix, unknown-prop and type diagnostics,
  golden, determinism, base and developer-class compile), `forms_codegen_runtime` (two Fields in a form, a value
  change through the generated paths, no GPU).

### 5.2 Form prop records (implemented)

`Form` is declared once as ordinary IR data in the same library table
(`src/compiler/lowering/src/library_components.cpp`) and imported from `"tessera"`; a project
component named `Form` wins, exactly like `Field`. Lowering emits a `Component` node and the caller
keeps a `Form` instance member; no state or validation logic lives in the library component.

| Prop | IR type | Default | Notes |
|---|---|---|---|
| `initial` | `list<string>` | `[]` | Field seeds as `name=value` pairs, in declaration order |
| `validate` | `callback` | none | Payload-free callback prop; runs after the controller validates |
| `onSubmit` | `callback` | none | Payload-free callback prop; runs only after a successful submit |
| `resetKey` | `int` | `0` | The controller resets each time the value changes (section 10.4) |
| `validateOnSubmit` | `bool` | `false` | Literal; submit validates untouched fields too (`require_touched_for_submit = false`) |
| `onDirty`, `onSubmitting`, `onSubmitted`, `onValid`, `onSubmitCount` | `TextChangeEvent` (callback) | none | Run when the flag changes: `value` is `"1"`/`"0"` (the count is a decimal); never during the first build |
| `children` | `children` | none | The static Children slot carrying the caller's Fields |

- **Controller ownership.** The generated `Form` struct is presentational (a container `View` plus
  its Slot). The *binding* lives in the component that owns the `Form` instance, because the
  `Field` instances are caller-owned slot content and a component instance is never inlined. For
  every `Form` instance codegen emits `<form_member>`: a
  `tessera::ui::forms::FormConfig`, a lazily emplaced
  `std::optional<tessera::ui::forms::Form>` controller (the `FormController` of section 8.1 is this
  library model; codegen adds no UI type), a `SubmitStatus`/report pair, a `FocusManager*`, and the
  per-Field `FieldId`/widget members. A host may set the config (for example
  `completion_queue`) before the first use; `form_<ordinal>()` returns the live controller.
- **Seeding.** `seed_form_<ordinal>()` runs once from `build()`, after `apply_props()` and before
  any slot content is built. It reads the `initial` prop (`name=value`, split at the first `=`),
  creates every Field declared in the tree even when `initial` omits it, and maps the controller
  `FieldId`s back to the generated Field members. `initial` must be a literal string array; a
  dynamic list is rejected (`TESSERA_CODEGEN_UNSUPPORTED`) because seeding is a one-time build-time
  contract. IR v1 has no record type, so the JSX object literal `initial={{ email: "" }}` is not
  lowered yet; `list<string>` is the canonical IR encoding of those pairs.
- **Rules are data, never generated evaluation.** A form-bound Field's `required` must be a literal
  bool and `validators` a literal string array. Codegen encodes `required`, `minLength:N`,
  `maxLength:N`, `pattern:GLOB`, `numMin:N`/`numMax:N` (integer bounds), `oneOf:A|B|C` (at most 32), `equalTo:FIELD` (a field of the same Form) as `tessera::ui::forms::SyncRule` records and calls
  `add_rule()`; the modifiers `message:TEXT` and `code:TEXT` override the issue of the rule before them and `optional` makes an empty value skip every rule but `required`. The forms library evaluates them. An unknown rule, a malformed bound, a dynamic
  `required`/`validators`, or more than the model's eight rules per field is a codegen error. The
  no-rule audit in `forms_codegen_tests` asserts that no generated translation unit contains rule
  evaluation and that a rule string appears only as prop data (plus its value hash).
- **Field resolution by `name`.** A `Field` inside a `Form` must have a non-empty string-literal
  `name`, unique within the form. `value`, `defaultValue`, `error` and `errors` are resolved from
  the controller by that name (`apply_form_fields_<ordinal>()`), so an explicit `value`/`error`
  prop inside a Form is **rejected loudly** instead of silently losing the controller binding; the
  documented precedence is "the controller owns these four props inside a Form". The refresh copies
  a string only when it changed, sets `error` from the first `Error` severity issue and `errors`
  from the stored issue list, and repaints the Field. Outside a Form, `Field` keeps the explicit
  prop behavior of section 5.1.
- **Edit path.** When a form-bound Field's slot root is a `TextInput`/`TextArea`, codegen binds a
  generated `TextChange` adapter: it invokes the Field's optional `onValidate` callback prop and
  calls `set_value()` on the controller, then refreshes the Field. The widget may not pass
  `value`/`defaultValue` or bind its own `onChange` inside a Form (both rejected). A wrapper node
  around the input is deferred; the direct widget is the common case.
- **What the widget paints.** A form-bound widget is a text field like any other: it paints the
  controller's value (seed, typed text, reset), and takes `placeholder`, `readOnly`, `secure`,
  `rows`, `wrap` and `onSubmit` as an unbound field does. A `secure` widget paints bullets, and the
  Field's `value` line stays empty for it; `onValidate` still receives the value.
- **Submit/validate/focus.** The host calls `submit_form_<ordinal>()` (returns the library's
  `SubmitResult`) and `validate_form_<ordinal>()`. Submit calls the controller's `submit()`: `Ok`
  invokes the `onSubmit` callback prop, `Pending` returns immediately (async work stays on the
  controller's `CompletionQueue`, never a UI-thread wait), and `Invalid` stores the first invalid
  Field's name in the report member and focuses that Field's slot widget through the
  `FocusManager` set with `set_form_focus()`. A successful submit clears the report. Validate runs
  the controller's `validate_all()`, invokes the `validate` callback prop, and refreshes the
  Fields.
- **Tests:** `forms_lowering` (import resolution and the prop records), `forms_form_codegen`
  (rejection matrix: controller-owned Field props, malformed/duplicate seeds, unknown or dynamic
  rules, duplicate names, nested Form, wrong callback shape), `forms_codegen` (generated shape,
  hash guards, golden, determinism, no-rule audit), `forms_codegen_runtime` (a scripted edit, a
  submit that focuses/reports the first invalid Field, async `Pending` through a
  `CompletionQueue`, no GPU); goldens `tests/golden/codegen/{Field,Form,FieldPage,FormPage}.*`.

### 5.3 `<form>` and submit/reset buttons (#1134)

The lowercase `form` tag is the library `Form` (`html-aliases.md` section 3.8, `library_lowering.cpp`), so
the controller binding of section 5.2 applies unchanged: `<form onSubmit={() => ...}>` is a `Form` whose
`onSubmit` callback prop runs after a successful submit. The file imports `Form` from `tessera-ui/Form`
like any library-lowered tag. The React submit idiom is accepted too (#1140 item 3):
`<form onSubmit={(e) => { e.preventDefault(); ... }}>` lowers to the same payload-free handler, because a
form never navigates and `preventDefault()` is a no-op; the parameter may be read only through that call
(any position among the statements), and every other read — including an annotated parameter or
`e.stopPropagation()` — keeps the callback-parameter rejection. The form is the only callback prop with
this exception; a `Form` component reference written with a capital `Form` keeps the strict shape.
A declared handler whose parameter is annotated `FormEvent` or `React.FormEvent<...>` follows the same rule:
`function submit(e: FormEvent) { e.preventDefault(); ... }` is payload-free.

- **Buttons.** `<button type="submit">` and `<button type="reset">` lower to an ordinary Button whose
  click carries the IR action `form::submit` / `form::reset` ([`ir-v1.md`](ir-v1.md) node `events`)
  instead of a handler id. Codegen resolves it to the nearest enclosing `Form` instance (the plan of
  section 5.2): the click adapter calls `submit_form_N()` (the controller's submit with focus and report)
  or the new `reset_form_N()`. A button of either type outside a `form` is a codegen error
  (`TESSERA_CODEGEN_UNSUPPORTED`); `onClick` beside `type="submit"|"reset"` is
  `TESSERA_IR_UNSUPPORTED`; `type="button"` is dropped.
- **Enter submits (#1140 item 2).** Enter (not Shift+Enter, not auto-repeat) in a single-line
  `TextInput` that is a form-bound `Field`'s slot widget submits the owning Form through the same
  `submit_form_N()` path as the submit button (validation, errors-visible, first-invalid
  focus/report, `onSubmit` on `Ok`; `Pending` returns without blocking). Order: the widget's own
  `onSubmit` handler, if any, runs first (it can observe the value; it cannot veto the submit),
  then the form submits. A `TextArea` never submits on Enter (the line break), a field outside any
  Form keeps its current Enter behavior, and the form binding owns a generated editor per text
  widget (the controller owns the value; `apply_form_fields_N` keeps the buffer synced, so a
  reset or external `set_value()` does not strand typed text). The submit rides the runtime's
  submit action, not a scene binding, because the editor takes six of the node's eight slots.
- **Reset.** `reset_form_N()` calls the controller's `reset()` (initial values, cleared touched/dirty/
  issues), hides the surfaced errors, clears the submit report and repaints every Field.
- **Buttons in list item templates (#1140 item 5).** A submit/reset button inside a `VirtualList`/
  `VirtualGrid` item template (or an eager `.map` template) binds the one enclosing `Form`: there is a
  single controller per `Form` instance, and `build_item_<n>()` realizes the button per row with the
  `this`-scoped adapter that calls `submit_form_N()`/`reset_form_N()`, exactly like a button in the
  Form's direct slot content. A template button with no enclosing `Form` is the same outside-a-`<form>`
  codegen error. A `Form` or `Field` *component* inside a template is a per-item binding and stays
  deferred (`TESSERA_CODEGEN_UNSUPPORTED`: "inside a list template is deferred; a per-item form binding
  needs per-item controller storage"); per-row forms await per-item controller storage, and a row
  template meanwhile cannot carry a `Field` (its text widget is deferred in templates too). The preview
  refuses the whole virtual collection (`TESSERA_SCENE_UNSUPPORTED`, `scene_build_walk.cpp`) because it
  realizes no rows; the refusal names the collection rather than leaving a button unrun.
- **Native `name`/`required`/`pattern` (#1140 item 1).** The library Field is the unit that carries
  `name`, `label`, `required` and `validators`; a bare `<input name required>` has no Field to bind on its
  own. Inside a `<form>`, a `label` + `input name` pair lowers onto a synthesized library `Field`: the
  label text becomes the `label` prop, `required` rides the `required` prop, and `pattern` becomes the
  `pattern:` glob validator. Two pair shapes are accepted: the wrapped form
  (`<label>Email<input name="email" required /></label>`, the label's one element child is the input,
  its static text before the input is the label) and the sibling form (`<label>Email</label>` immediately
  before the input). The synthesized node is the ordinary `comp::Field` Component IR the explicit
  `<Field name="email" label="Email" required>` produces, with the input itself as the slot widget, so
  the section 5.2 binding (seeds, rules, edit routing, submit) consumes it unchanged; the bundled `Field`
  declaration and its parts join the module without an import, unless a project component named `Field`
  already won. `pattern` keeps its HTML meaning -- a regular expression anchored to the whole value --
  and maps only where the schema importer's regex-to-glob conversion is exact (anchors, literals, `.`,
  `.*`, `.+`); a pattern the glob cannot say (classes, groups, quantifiers) is `TESSERA_JSX_SUBSET_HTML_ATTR`
  naming `pattern`, never approximated. Every other shape keeps its named rejection, all
  `TESSERA_JSX_SUBSET_HTML_ATTR` with the pointer to `Field`: `name` without a label pair, `required` or
  `pattern` without `name`, the pair outside a `<form>`, and `form` always (a Field binds the nearest
  enclosing `<form>`). `select` and the date/time/file inputs are #1132 and #1133. Tests:
  `lowering_native_field` (both pair shapes, the pattern mapping and every rejection),
  `forms_codegen`/`forms_codegen_runtime` (`NativeFieldPage.*`: the synthesized Field binds, edits,
  validates and submits like an explicit one).
- **Preview.** The scene-build preview (`tools/codegen/scene_session_form.cpp`) runs the same
  binding over a real `forms::Form` controller: a scripted click on a submit/reset button performs
  `submit_form_N`/`reset_form_N` (seeds, rules, first-invalid focus/report, `onSubmit`/`validate`),
  a committed edit in a form-bound widget reaches the controller as the generated adapter's
  `set_value`, and a scripted Enter (`KeyDown` Enter) in a focused form-bound single-line field
  submits its Form after the edit fold (multiline fields install no submit action). A form whose
  seeds or rules the collection cannot model keeps its buttons unrun with a named reason instead
  of a guessed binding (and its fields install no Enter submit). The form-state notifications of
  section 10.4 (`onDirty`/`onSubmitting`/`onSubmitted`/`onValid`/`onSubmitCount`, `resetKey`) are
  not modeled in the preview.
- **Tests:** `lowering_tag_controls` (form and button lowering, diagnostics, the `preventDefault`
  idiom and its rejections), `forms_form_codegen`
  (button outside a Form; the payload-free `onSubmit` shape and its parameterized twin; a widget's
  own `onSubmit` keeps both paths; template buttons bind the enclosing Form, a template Form/Field
  is rejected; `forms_template_codegen`),
  `forms_codegen_runtime` (a submit click focuses/reports and runs `onSubmit`; a reset click
  restores the seeds; a realized row's submit/reset button drives the same single controller;
  Enter in a form-bound field submits the same way, and multiline Enter inserts the break),
  `scene_input` and `scene_form_session` (the preview's scripted submit/reset clicks and Enter in a
  form-bound field run the controller action; a virtual collection inside a Form is refused by
  name); golden `tests/golden/codegen/FormPage.*`.

## 6. Accessibility

- Every field has a programmatic label; placeholders are not labels.
- Errors are associated with the field and announced once; error summary links to fields.
- Focus first invalid; focus order follows visual/logical order.
- Required/disabled/read-only/invalid states are exposed.
- Touch targets and text scale follow accessibility rules.
- Async validation announces busy/done at a bounded rate.

## 7. Testing

- Field state transitions (dirty/touched/valid/submitting).
- Sync/async validation, stale results, cancellation, debounce.
- Cross-field rules and dependency order.
- Submit success/failure, focus first invalid, double-submit, reset.
- Autofill/password/secure behavior; disabled/conditional fields.
- Accessibility snapshots and error announcements.
- Headless form scripts; deterministic async with fake clock.

## 8. Security and privacy

- Never log passwords/secure values; redact snapshots/traces.
- Validate all input server-side too; client validation is UX.
- Bound field sizes, error lists, and async validators.
- Treat pasted/dropped content as untrusted.
- No arbitrary validators from runtime data; validators are compiled handlers.

## 8.1 Detail design

Ownership:

| Component | Owns | Does not own |
|---|---|---|
| `FormController` | field registry/order, values, submit state, focus-first-invalid | Widget rendering |
| `FieldState<T>` | value/initial/dirty/touched/issues/epoch | Async transport |
| `ValidationPipeline` | sync/async validation scheduling, cancellation | Error localization |
| `TextInput/TextArea` | editing state/selection/IME (input method editor) | Form value ownership |
| `Field` library component | label/help/error/aria wiring | Validation rules |

Recommended field types: `bool`, `int`, `float`, `string`, `enum`, `date/time`, `uuid`,
`file-ref`, and arrays of these. Values are serializable; no closures/pointers. Field identity
is a stable path (`billing.address.line1`, `items[0].sku`) with keyed arrays.

State machine per field:

```text
Pristine -> Dirty -> Validating -> Valid
                         \-> Invalid
Dirty/Valid/Invalid -> Submitting -> Submitted
                         \-> SubmitError
Reset -> Pristine (initial values, selection, issues)
```

Validation pipeline:

```text
value/props change -> sync validators -> visible issues
  -> schedule async validator (debounce/cancel by epoch)
  -> apply only if (field, value, form epoch) still current
  -> cross-field validators run after field results settle
```

- Sync validators are pure and fast; async validators are cancellable and deduped.
- Cross-field validation receives an immutable value snapshot; cycles are rejected at build
  time or evaluated in a fixed topological order.
- Server errors map by field path + code; unknown paths become form-level issues.
- Validation does not submit; submit runs validation and waits for settling.

JSX/library contract:

```tsx
<Form initial={initial} validate={validate} onSubmit={submit}>
  <Field name="email" label="Email" required>
    <TextInput inputMode="email" autofill="email" />
  </Field>
</Form>
```

- `Form` owns values; `Field` reads/writes by name; `TextInput` remains controlled internally
  through the field binding.
- Arrays use stable keys; adding/removing/reordering preserves field state by key.
- `reset` restores initial values/selection/issues; `resetField` is explicit.
- `submit` is deduped by epoch; abort cancels validation/submit and shows no stale error.

Failure/races:

- Async validation result after value change/unmount is discarded by epoch.
- Reset during submit aborts submit and invalidates its epoch.
- Double-submit returns the same in-flight result or is ignored (which one is not specified here).
- External value updates merge only for untouched fields by default; touched fields keep user
  input and surface a conflict.
- Autofill is a normal value change with a distinct source for UX/diagnostics.

Gap-closure decisions:

Gap IDs below (`G-10`, `G-11`) refer to the entries in
[`app-completeness-gap-resolutions-v1.md`](../architecture/app-completeness-gap-resolutions-v1.md)
(resolutions of gaps found by the app-completeness cross-check).

- **G-10**: form schema/types are generated from field declarations; nested paths and keyed
  arrays are supported; cross-field validators run in topological order and cycles are compile
  errors.
- **G-11**: server errors map to `Issue{path,code,severity,message_key}`; reset/submit use
  epochs; autofill is a value source. Untouched fields may merge external values; touched fields
  keep user input and surface a conflict issue.

## 8.1 Implemented core (task-78)

`include/tessera/ui/forms/form_types.hpp` + [`form_model.hpp`](../../include/tessera/ui/forms/form_model.hpp)
(library `tessera_forms`) implement the bounded deterministic core; widgets, generated bindings and
accessibility wiring are not part of this slice.

- **Model:** `FieldId` is stable and assigned 1..N in declaration order; `FormValue` is string
  (bounded by `FormConfig::max_value_bytes`, default 4096), enum (`int32`) or bool; each field has
  value/initial, dirty/touched/disabled/read-only, `ValidationState` (`Unknown/Valid/Invalid/
  Pending`) and a bounded issue list. Caps: `max_fields = 32`, `max_rules_per_field = 8`,
  `max_issues_per_field = 4` (stored, in rule order) with `issue_count` retaining the total,
  `max_name_bytes = 64` (names truncate at a UTF-8 boundary), `max_value_bytes = 4096` (larger
  values are rejected), plus code/message/pattern caps. Adding beyond a cap returns false/nullopt.
- **Rules:** `required` (string non-empty / bool true / enum >= 0), min/max length counted in UTF-8
  code points (strings only; other kinds get `length_expects_string`), `pattern` glob (`*` any run,
  `?` one code point, literals otherwise; strings only), integer `numeric_range` (strictly parsed
  string or enum; `not_numeric` otherwise), `equal_to` another field's current value (dependent
  fields are re-evaluated once, non-transitively, so cycles cannot recurse), and a pure `custom`
  callback returning an issue value or nullopt (a throw maps to `custom_exception`). Synchronous
  evaluation runs on value change, touch/blur, explicit validation and submit; results are values
  and the same input gives the same output.
- **Async seam:** `AsyncValidateFn = std::function<runtime::Task<bool>(TaskContext, const
  FormValue&)>` runs through a bridge coroutine on `FormConfig::completion_queue`; the form never
  blocks. Pending is visible, completion is driven by the existing queue drain (single-thread UI
  affinity: drain on the UI thread), stale results are discarded by the per-field value epoch, a
  value change cancels the in-flight token, and the destructor cancels everything so no callback
  runs after teardown. Default trigger is blur + submit; `validate_async_on_change` opts into
  per-change scheduling (debouncing is deferred). Without a queue, async rules are ignored and the
  synchronous result stands.
- **Submit:** `can_submit()` is true only when every enabled field is `Valid` and touched
  (`require_touched_for_submit`); `submit()` validates, returns `Pending` with the pending count
  while async work is in flight, `Invalid` with the first blocking/untouched field, or `Ok`. The
  model performs no I/O (the caller performs the request) and never partially submits. `reset()` /
  `reset_field()` restore initial values, clear dirty/touched/issues and cancel async work; disabled
  fields are excluded from gating.
- **Tests:** `forms_model` (rule matrix and boundaries, policy/flags, error caps/order, field/
  rule/config caps, submit paths, determinism) and `forms_async` (pending visibility, queue-driven
  completion, async invalid, stale discard, cancellation, on-change policy, submit while pending,
  no-queue fallback, destructor safety, determinism).
- **Compiler path (task-90, task-103):** `Field` and `Form` are IR data
  (`make_library_component`) injected when a file imports them from `"tessera"`; a project
  component of the same name wins. Lowering emits ordinary `Component` nodes: `Field` carries the
  prop records of section 5.1 and codegen assigns the value props and binds the `onValidate`
  callback prop, while the caller's widget rides the static `Children` slot. `Form` carries the
  records of section 5.2; codegen emits the controller binding described there (seed from
  `initial`, `Field` `value`/`error`/`errors` by `name`, edit routing, submit/validate with
  focus-first-invalid). Tests: `forms_lowering`, `forms_form_codegen`, `forms_codegen`,
  `forms_codegen_runtime`; goldens `tests/golden/codegen/{Field,Form,FieldPage,FormPage}.*`.
- **Deferrals:** cross-field dependencies beyond `equal_to`, localized messages, accessibility
  error wiring/announcements, server-side validation, form-level async rules, debounce/dedup,
  conditional fields, field arrays/keyed identity, typed (non-string) generated field values,
  dynamic `initial`/`required`/`validators`, an object-literal `initial` (needs object-literal
  lowering; `list<string>` pairs are the interim encoding), widget wrappers around a Field's input,
  and widgets/generated bindings beyond the text edit path.

## 10. react-hook-form and zod bridge (ADR-107, #1532)

Decision: [ADR-107](../../decisions/ADR-107-forms-bridge-react-hook-form-zod.md). The bridge is a
*model mapping* over the core of section 8.1, in the `tessera_forms` library; it adds no runtime
JavaScript. Section 10.4 is the front-end lowering of `useForm`/`register`/`Controller` onto it.

| react-hook-form / zod | Tessera | Notes |
|---|---|---|
| `useForm()`, `formState.isDirty` | `Form` + `FormSession::is_dirty()` | any field's value differs from its initial |
| `formState.isSubmitting/isSubmitted/submitCount` | `FormSession` | epoch-deduped; no wait on the UI thread |
| `handleSubmit` | `FormSession::begin_submit()` then `finish_submit(epoch, errors)` | a second `begin` while in flight is deduped; a stale epoch is ignored |
| `reset(values)` | `FormSession::reset(values)` | named fields get a new initial; unknown name rejects the whole reset; in-flight submit goes stale |
| `setError`, server errors | `ServerError{path, code, message}` | known path -> field issue; unknown path -> form-level issue (G-11) |
| `register("x")`, `Controller` | `Field name="x"` (section 5) | the controller binding of section 5.2 |
| `useFieldArray` | `FieldArray` | stable row keys, `items[2].sku` paths, min/max rows, dirty vs baseline |
| `zodResolver(schema)` | `import_zod_schema(text)` + `apply_schema(form, schema)` | text only; nothing is evaluated |

`FormSession::begin_submit()` runs `Form::submit()`. react-hook-form validates every field on submit
regardless of touch, so a ported form sets `FormConfig::require_touched_for_submit = false`.

### 10.1 Schema import (subset)

`import_zod_schema` scans the text of a `z.object({...})` expression. Supported:

| zod | Rule matrix | Notes |
|---|---|---|
| `z.coerce.string()` / `.number()` | as the plain type | a form value is a string already |
| `z.string().min(1)` / `.nonempty()` | `Required` | `min(n>1)` is `MinLength`; `max(n)` `MaxLength`; `length(n)` both |
| `z.string().email()/.url()/.uuid()` | `Pattern` glob, code `email`/`url`/`uuid` | shape check, deliberately looser than the zod regex |
| `.regex(/^AB-.*$/)` | `Pattern` | only anchors, literals, `.`, `.*`, `.+`; flags other than `u`, classes, groups: dropped |
| `.startsWith/.endsWith/.includes(lit)` | `Pattern` | literal must not contain `*` or `?` |
| `z.number().int().min/max/gt/gte/lt/lte/positive/...` | `NumericRange` | integer bounds only; non-`.int()` warns `float_number` |
| `z.enum([...])`, `z.literal("x")` | `Custom` one-of (code `enum`) | at most 32 values |
| `z.boolean()`, `z.literal(true)` | none, `Required` | |
| `.optional()/.nullable()/.nullish()` | rules skip an empty value | `Required` is dropped |
| `.default(x)` | initial value | literals only |
| `z.object({...})` nested | dotted field names (`billing.city`) | depth <= 8 |
| `.refine((d) => d.a === d.b)` on an object | `EqualTo` on the later field | any other refine/superRefine/transform is dropped |
| `z.array(...).min/max/length/nonempty` | `SchemaArray` -> `FieldArray` | primitive element = column `value` |
| second argument message (string or `{message}`) | issue message | the code stays the matrix code |

- Anything else (`z.date`, `union`, unknown methods, non-glob regex, float bounds, more than 8 rules
  on a field) is a `Warning` diagnostic with the field path and a stable code; the constraint is
  dropped, never kept as a no-op, so the report names what is now server-side only. Syntax outside
  the subset is an `Error` diagnostic and the import is partial (`ok()` is false).
- Deterministic and bounded: no recursion beyond depth 8, every scan loop consumes input.
- Tests: `forms_schema_import` (mapping, optional, messages, equality, arrays, diagnostics, rule
  cap, syntax errors), `forms_field_array`, `forms_session`; `port_check` classifies
  `react-hook-form`, `zod` and `@hookform/resolvers` (class B since the lowering of section 10.4).

### 10.2 FieldArray

A `FieldArray` owns rows; each row is a `Form` built from the same columns, so per-row rules,
touched and issues work unchanged. Row keys (`RowKey`) are never reused. `append/prepend/insert`
create rows (cap `FieldArrayConfig::max_rows`, default 64, lowered by a schema `max`); `remove`,
`move`, `swap` keep the keys, so state follows the row. Removing below `min_rows` is allowed and
reported as `ArrayIssue::TooFew`; the UI gates it. `dirty()` compares row keys and order with the
baseline set at construction or `reset_to(rows)`; `reset_to` is atomic (a bad row leaves the old
rows) and assigns fresh keys, `reset()` restores the baseline rows.

### 10.3 Not done

`useFieldArray` (a list editor in the generated Form; the model of section 10.2 exists), `useWatch`,
`watch` without a literal field name,
`trigger`, `setFocus`, `setValue`/`getValues`, `mode`/`reValidateMode` (accepted and ignored with a warning: the
generated form validates on blur and submit), `reset(values)`, async handlers and async zod refinements,
`FormProvider`/`useFormContext`, non-text controls (a checkbox, radio or select is refused), a typed value
(`z.infer<typeof schema>` is accepted as a name only), and a float `NumericRange`.

### 10.4 The front-end lowering (shim) and the codemod

The forms shim (`src/compiler/analyzer/src/shim_forms*.cpp`) is a pass of the shim family
([`router-shim-v1.md`](router-shim-v1.md)): `react-hook-form`, `@hookform/resolvers/zod` and `zod` imports are
checked against a coverage table and the covered forms are rewritten into the subset code of section 5, so no IR
kind is added and no JavaScript runs. A name outside the table is `TESSERA_SHIM_UNSUPPORTED`; a covered name used
in a form outside it is `TESSERA_FORMS_UNSUPPORTED` with the accepted form in the suggestion.

| react-hook-form / zod | Lowered to | Notes |
|---|---|---|
| `const { register, handleSubmit, reset, control, formState: { errors, isDirty, ... } } = useForm({ resolver, defaultValues })` | states and a `Form` | destructured only; `formState` members: `errors`, `isDirty`, `isSubmitting`, `isSubmitted`, `isValid`, `submitCount` |
| `<form onSubmit={handleSubmit(fn)}>` | `<Form initial onSubmit={fn} validateOnSubmit ...>` | `initial` lists the registered fields in JSX order, seeded from `defaultValues` (else the schema `.default`, else empty); other `<form>` attributes move to a `View` inside |
| `<input {...register("a", opts)} />`, `<textarea>` | `<Field name="a" validators={[...]}>` around the input | `opts`: `required`, `minLength`, `maxLength`, `min`, `max` (number or `{ value, message }`), `valueAsNumber`; others warn and are dropped |
| `<Controller name control render={({ field }) => <input {...field} />} />` | the same Field | `field.*` attributes are removed; `rules` is the `opts` object; only a text widget |
| `{errors.a && <p>{errors.a.message}</p>}` | removed | the Field renders its own error; `errors` anywhere else is refused |
| `isDirty`, `isSubmitting`, `isSubmitted`, `isValid`, `submitCount` | states of the same names | set by the Form's `on...` callback props (section 5.2); never during the first build |
| `watch("a")`, `getValues("a")` | the same mirror state `data.a` reads | one literal field name, registered by an input |
| `reset()` in a handler or a handler prop | `setTsrFormResetKey(tsrFormResetKey + 1)` | the Form resets on a changed `resetKey`, which restores the defaults and clears touched, dirty, issues, `isSubmitted` and `submitCount` |
| `data.a` (also `data.a.b`, or a destructured parameter) in the `handleSubmit` handler | a string state `tsrValue_a`, read through `parseIntOr(..., 0)` for a number field | the mirror is set by the Field's `onValidate` on every edit and on a reset; `data` as a whole is refused |
| `z.object({...})` of `zodResolver(schema)` | each field's `validators` | the const must be in the same file and is removed |

The zod subset is that of section 10.1, spelled as the `validators` entries of section 5.2: `min(1)` is `required`,
`min(n)`/`max(n)`/`length(n)` are `minLength`/`maxLength`, `email`/`url`/`uuid` are `pattern:` globs with their
messages, `startsWith`/`endsWith`/`includes` globs, `z.number().int()` bounds (`min`, `max`, `gt`, `gte`, `lt`,
`lte`, `positive`, `negative`, `nonnegative`, `nonpositive`) are `numMin`/`numMax`, `z.enum`/`z.literal` is `oneOf`,
`.optional()`/`.nullable()`/`.nullish()`/`.default(x)` add `optional`, a nested `z.object` flattens to dotted names, and
`.refine((d) => d.a === d.b, { path: ["b"], message })` is `equalTo:a` on `b`. A second argument (string or
`{ message }`) is the `message:` of the rule. What the matrix cannot say (`regex`, unions, transforms, other
refinements, a float `z.number()`) is a `TESSERA_FORMS_SCHEMA` warning naming the field and the method: the
constraint is dropped and checked on the server only, never kept as a no-op.

Behavior differences to know when porting: the Field renders the error text itself; `isSubmitting` is true only
while an async validator is pending (the submit handler is synchronous); validation timing is blur plus submit
whatever `mode` says; a submit validates every field (`validateOnSubmit`), as react-hook-form does.

**Codemod.** `tessera_codegen --codemod-forms FILE.tsx` prints the explicit form of a file (or rewrites it with
`--write`): the same `Form`/`Field` JSX, state declarations and `resetKey` calls the shim produces at compile time,
and the `react-hook-form`/`zod` imports replaced by `import { Field } from "tessera-ui/Field"` and `import { Form } from "tessera-ui/Form"`. Every change the
shim makes to its AST also records a text edit, so the two cannot disagree and everything else in the file
(comments, formatting, handlers) is kept byte for byte. It stops with the shim's diagnostics (exit 1) and rewrites
nothing when the file uses an unsupported form.

Tests: `shim_forms` (the lowered IR and every refusal), `forms_model` (the rule data), `forms_codegen` /
`forms_form_codegen` (the extended rule encoding and the state props), `forms_codemod` (the edits), `port_check`
(class B), and `forms_rhf`: `samples/forms-rhf` is a real react-hook-form + zod file compiled with
`tessera_codegen_cli` and driven under `tessera_testing`'s TestApp (field edits as the widget's `TextChange` event, taps, a refused submit per
rule family, a valid submit, `reset`, the `formState` flags). The test dispatches `TextChange` itself because the form
binding owns the widget's value, so the widget has no text runtime for TestApp's `type_text` (EditText) path to drive.

## 9. Deferred/open questions

Each item is unresolved (no decision yet) unless it says otherwise. V1 is the first-release
scope ([AGENTS.md](../../AGENTS.md#non-negotiables) rule 8, "V1 scope discipline").

- Multi-step/wizard forms and file fields: no decision yet.
- Server-provided validation schemas/dynamic rules (not in V1).
- Draft persistence conflict merge across windows: no decision yet.
- Whether `Field` ships as a library component or an intrinsic wrapper: **resolved** - library
  component, no intrinsic node kind; the compiler emits its props through the ordinary component
  path (section 5.1, Q-09).
- Field-level vs form-level async validation scheduling: no decision yet.
- Dynamic field arrays and keyed field identity are defined; large-array performance is open.
- The generated form binding covers string field values only; typed (bool/enum/int) generated
  values, dynamic `initial`/`required`/`validators`, and the JSX object-literal `initial` shorthand
  are deferred (section 5.2). Whether a future `FormController` type should wrap the library
  `Form` model for widget/a11y wiring is open; codegen binds the model directly today.
