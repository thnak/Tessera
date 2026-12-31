# ADR-165: Field arrays are a FieldArray component whose rows are per-item components

- Status: Proposed
- Date: 2026-12-31
- Area: compiler
- Issues: #1532
- Amends: ADR-107
- Evidence: [field_array.hpp](../include/tessera/ui/forms/field_array.hpp) is the existing row model; [form_binding.hpp](../src/compiler/codegen/src/forms/form_binding.hpp) is the static binding this extends. Not implemented.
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
   move. Today only the generated code has been checked, not a built app. If it fails, fix it first.
1. `FieldArray` and a hand-written row component: seeding, edit, `append`, `remove`, submit with
   records.
2. The shim and codemod for `useFieldArray` with `append` and `remove`.
3. The other methods, `useWatch`, `min`/`max` messages, `reset`.
4. Preview and interpreter parity for anything not covered above.

## Consequences

- A ported line-item editor keeps its shape; the generated row is visible through the codemod.
- Removed rows' instances are parked by the list machinery although their keys never return.
  `FieldArray` must drop them, or memory grows with every remove.
- A row component is a second component to read when debugging a ported form.

## Alternatives

- **Text widgets and per-item form controllers in any list template.** More general, but it needs
  text editing inside templates, which is deferred, and a second binding path.
- **Expand `maxRows` static copies.** No new runtime path, but the code size grows with the cap and
  insert or move would shuffle widget state between rows.
