# ADR-165: Field arrays are a FieldArray component whose rows are per-item components

- Status: Proposed
- Date: 2026-12-31
- Area: compiler
- Issues: #1532
- Amends: ADR-107
- Evidence: [field_array.hpp](../include/tessera/ui/forms/field_array.hpp) is the existing row model; [form_binding.hpp](../src/compiler/codegen/src/forms/form_binding.hpp) is the static binding this extends. `FieldArray` itself is not implemented. Slice 0 is proven by `row_instances`, `row_memory` ([tests/unit/row_instances](../tests/unit/row_instances/)) and `scene_row_instances`.
- Related: [forms-bridge-v1.md](../docs/specs/forms-bridge-v1.md), [ADR-164](ADR-164-secret-state.md)

## Context

`useFieldArray` is the last large react-hook-form feature the bridge lacks. The `FieldArray` model
exists (bounded rows with stable keys, each row a `Form`), but nothing generates against it. The
generated binding needs every `Field` name at compile time, a `Field` is rejected inside a list
template, and so is a `TextInput`. A component instance inside a list template is supported: one per
item, and the item key owns its state.

## Decision

1. **A library component `FieldArray` with an inline render function**, the shape Formik and
   react-hook-form users already write. Rows are ordinary JSX with ordinary closures: no column list
   and no action strings.

   ```tsx
   <Form initial={{ friends: ["jared", "ian", "brent"] }} onSubmit={save}>
     <FieldArray name="friends">
       {(friends) => (
         <View>
           {friends.map((friend, index) => (
             <View key={friend.id}>
               <Field name={`friends.${index}`}><TextInput /></Field>
               <button type="button" onClick={() => friends.remove(index)}>-</button>
               <button type="button" onClick={() => friends.insert(index, "")}>+</button>
             </View>
           ))}
           {friends.length === 0 && (
             <button type="button" onClick={() => friends.append("")}>Add a friend</button>
           )}
         </View>
       )}
     </FieldArray>
     <button type="submit">Submit</button>
   </Form>
   ```

   The function is not a runtime closure. The compiler reads it, as it reads a `.map` callback.
   `initial` takes an object literal, which replaces today's `"name=value"` strings.
2. **The compiler turns the `.map` body into a row component**, instanced once per row. Each
   instance receives its row's `Form` and index, and its `Field` elements bind to that row form as
   top-level fields bind to the outer one. The text widgets live in the component, so the template
   restriction does not apply. The list key is the `RowKey` whatever `key` says, so focus, typed
   text and errors follow the row through insert, remove and move.
3. **Columns and rules are read at compile time** from the row's `Field` elements. A list of plain
   values (`friends.${index}`) has one unnamed column; a list of objects uses
   `items.${index}.sku`.
4. **A value or callback the row reads from outside** becomes a prop of the row component.
   `useFieldArray` lowers onto the same component: `register` becomes a `Field`, and
   `errors.items?.[index]?.sku` is removed like other errors.
5. **Methods:** `append`, `prepend`, `insert`, `remove`, `move`, `swap`, `update` and
   `replace`. The model gains `update` and a `replace` that keeps the reset baseline. As in
   react-hook-form, `append` focuses the new row's first field.
6. **The submit handler reads `data.items`** as a list of records generated from the schema
   (`z.array(z.object(...))`) or the columns, built from the rows at submit time.
7. **`useWatch({ name: "items" })`** (totals, counts) reads a mirrored list of the same records,
   updated on each edit and row change.
8. **State:** `isDirty` and `isValid` include the arrays, `reset()` restores the baseline rows,
   and the schema's `min`/`max` message is rendered by the `FieldArray`. A `secure` column is
   secret in every mirror and record (ADR-164).

## Limits in the first version

Refused with `TESSERA_FORMS_UNSUPPORTED` and a suggestion:

- a field array inside a field array;
- `useFieldArray` in a child component that gets `control` as a prop, or through `useFormContext`;
- a row field name other than `<array>.${index}.<column>`;
- a row body that is not one element.

Rows are capped by `maxRows` (default 64) and are not virtualized. The outer `Form` cap of 32
fields does not count row fields; each row form has its own.

## Slices

Each is one landing with tests and preview parity.

0. **Proof:** a generated app with a text input in a per-item component: type, remove the row above,
   move. Done, see [Slice 0 results](#slice-0-results).
1. `FieldArray` and a hand-written row component: seeding, edit, `append`, `remove`, submit with
   records.
2. The shim and codemod for `useFieldArray` with `append` and `remove`.
3. The other methods, `useWatch`, `min`/`max` messages, `reset`.
4. Preview and interpreter parity for anything not covered above.

## Slice 0 results

Proven in a generated app under `TestApp`, and in the preview session:

- A controlled `TextInput` in a per-item component keeps its text, component state, focus and caret
  while the row above is removed and rows are inserted, swapped and rotated. A removed focused row
  leaves nothing focused, and a new row starts fresh.
- A per-item instance can own a `Form` with `Field` elements and its own submit button; the
  controller, errors and submit state follow the row. Only a `Form` or `Field` written directly in
  the list template is refused.
- The preview named instance state by position and shared one `Form` controller between instances
  (a crash). Both are fixed.

Not possible today, so slice 1 builds it:

- A component cannot **receive** a `forms::Form`: there is no prop type for it, and a generated
  binding always owns `std::optional<forms::Form>` and seeds it from a literal `initial`. The row
  component needs a borrowed mode. `collect_form_plan`
  ([form_binding.cpp](../src/compiler/codegen/src/forms/form_binding.cpp)) plans a binding for the
  synthesized row without a `Form` element; `emit_form_declarations` and the `seed_form` part of
  `emit_form_source` ([emit_forms.cpp](../src/compiler/codegen/src/forms/emit_forms.cpp)) emit a
  `forms::Form*` and resolve ids with `find_field`, leaving columns and rules to the array;
  `emit_apply_list` and `emit_apply_item`
  ([emit_list.cpp](../src/compiler/codegen/src/children/emit_list.cpp),
  [emit_item_content.cpp](../src/compiler/codegen/src/children/emit_item_content.cpp)) set the
  pointer and index on each instance outside the IR props, and set it again when it changes.
  `list_parks_rows`
  ([emit_dynamic_plan_query.cpp](../src/compiler/codegen/src/plan/emit_dynamic_plan_query.cpp))
  returns false for an array list. The preview needs the same borrowed controller
  (`scene_form.cpp`, `scene_session_form.cpp`).
- Nothing generated calls `set_form_focus`, so a form inside an instance cannot focus its first
  invalid field, and `append` focusing the new row needs the focus manager lent to the instance.
- A submit refuses a field nothing has touched unless the `Form` sets `validateOnSubmit`, and no
  generated code marks a field touched on blur, although
  [forms-and-validation-v1.md](../docs/specs/forms-and-validation-v1.md) sections 1 and 2 say blur
  does. The array and its rows must submit with `require_touched_for_submit = false`; the example
  above needs `validateOnSubmit` until blur is wired.

## Consequences

- A ported line-item editor keeps its shape; the generated row is visible through the codemod.
- The list machinery parks removed rows
  ([ADR-095](ADR-095-park-removed-list-rows.md)). It does not grow without bound: a list holds at
  most `max(512, peak rows)` parked rows, each for 256 list changes. The measured heap is flat from
  256 to 1280 append and remove cycles, at about 3.8 KB a parked row (Linux, GCC, two small row
  components). An array list must still not park: its keys never return, a parked row would keep
  the values the user removed (secrets included), and its borrowed `Form` would be destroyed.
- `FieldArray::reset()` restores the **baseline keys** with new `Form` objects. A row instance
  matched by key would keep the old pointer and editor, so `reset()` must assign fresh keys (as
  `reset_to` does and react-hook-form's `reset` does) before anything binds to a row.
- A row component is a second component to read when debugging a ported form.

## Alternatives

- **Text widgets and per-item form controllers in any list template.** More general, but it needs
  text editing inside templates, which is deferred, and a second binding path.
- **Expand `maxRows` static copies.** No new runtime path, but the code size grows with the cap and
  insert or move would shuffle widget state between rows.

## Slice 1 as built

- The rows are lowered before the IR: the front end writes the row component, the row-key state and
  the `columns`/`seed` props, so the list, the component instances and the state are ordinary IR.
  The one addition is the `fieldArray` action of
  [ir-v1.md](../docs/specs/ir-v1.md) (`x.append/insert/remove`), because a handler cannot name
  the model otherwise.
- The component that owns the `Form` owns the `forms::FieldArray` and mirrors its keys into the
  row state. A row is lent the array, not a `Form`: it looks its row up by `rowKey` on each use,
  so a removed row leaves no dangling pointer.
- A submit validates every row. An invalid field outside the arrays takes focus before an invalid
  row field, whatever their document order.
- `onSubmit={(data) => ...}` (inline or a `const` of the component) reads `data.<array>`: a list of
  strings for a single unnamed column, else a list of records whose members are the columns. The
  values sit in state only for the call. Any other read of `data`, and an `async` handler that
  reads it, is `TESSERA_FORMS_UNSUPPORTED`.
- The preview runs the same behaviour: rows are session Forms keyed by row key, over the ordinary
  row-key state (`scene_session_arrays.cpp`, `scene_field_array`).
  [samples/field-array](../samples/field-array/) is the example above.
