# ADR-107: react-hook-form and zod bridge for forms

- Status: Implemented
- Date: 2026-12-08
- Area: app-framework
- Issues: #1532
- Evidence: [form_session.cpp](../src/ui/forms/form_session.cpp), [schema_import.cpp](../src/ui/forms/schema_import.cpp) and [forms_codemod_tests.cpp](../tests/unit/forms_codemod_tests.cpp) implement the forms bridge.
- Related: [forms-and-validation-v1.md](../docs/specs/forms-and-validation-v1.md) section 10,
  [ADR-029](ADR-029-interaction-completeness.md), [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md),
  [ADR-075](ADR-075-fetch-shim-and-query-layer.md), issue #1532

## Context

A ported React admin app uses react-hook-form (`useForm`, `register`, `Controller`,
`useFieldArray`) with zod schemas. ADR-058 listed forms libraries as "no schema library", and the
core model (`Form`/`Field`, rule matrix, async seam) has no field arrays, no submit bookkeeping
beyond `submit()`, no `reset(values)` and no server-error mapping. The port-check tool reported the
packages through the class-D wildcard with no useful replacement.

## Decision

1. **Model first, no JS runtime.** The bridge is C++ in `tessera_forms`: `FormSession` (the
   `formState` facade), `FieldArray`, and `import_zod_schema`. Production keeps no JS/React runtime
   (ADR-058). The front-end lowering of the hooks is a follow-up that targets these types.
2. **zod import reads text, maps to the existing matrix.** A tolerant scanner reads a `z.object`
   expression (never evaluates it) and produces `SchemaField` rules: Required, Min/MaxLength,
   Pattern (glob), NumericRange (integer), `Custom` one-of for enums, `EqualTo` for the
   `a === b` object refine. No new `RuleKind` is added; schema messages and codes are carried by
   wrapping a matrix rule in a `Custom` closure that delegates to it.
3. **Honest losses.** A construct the matrix cannot express is dropped with a `Warning` diagnostic
   (path + stable code), never silently kept as a no-op; syntax outside the subset is an `Error`.
   Regexes convert only when they fit the glob; otherwise the rule is dropped and reported. Float
   ranges are integer-only (warning `float_number`).
4. **FieldArray = keyed rows of small Forms.** Keys are never reused and survive
   insert/remove/move; `items[i].col` paths are computed per position. Per-row validation reuses
   the Form model; `reset_to` is atomic. Bounded by `max_rows` (64).
5. **FormSession owns only FormState.** Submitting/submitted/count/epoch; `begin_submit` dedupes a
   second call; a stale epoch (after reset or a newer submit) is ignored. Server errors map by
   path to field issues (G-11) and unknown paths to form-level issues. `Form` gains only
   `add_form_issue`.
6. **port-check.** `react-hook-form`, `zod` and `@hookform/resolvers` get explicit class-D rows naming
   the mapping until a JS-level lowering exists (class B would promise a shim that is not there).

## Consequences

- A port can translate a zod schema and a form's state surface now, in tests, without GPU or JS.
- Constraints dropped by the import exist only on the server; the diagnostics list them.
- `Form` has a fixed field cap of 32 per form; a `FieldArray` row is a separate Form, so large
  lists do not consume the parent cap. Performance of very large arrays remains open (spec 9).

## Alternatives

- A new `RuleKind::OneOf/Email/Regex`: rejected for the model slice to keep the generated-code rule
  encoding unchanged; superseded by the amendment, where the lowering needs `OneOf` as data (`Email` and
  `Regex` stay `Pattern` globs).
- A JS-side shim (zod subset in an embedded interpreter): rejected, no JS in production (ADR-058).
- Class B in port-check now: rejected, no shim exists yet.

## Amendment (2026-12-09): the lowering and the codemod

Issue #1532 follow-up. The model slice above is unchanged; this adds the front-end half it named.

7. **A shim pass, not a new IR.** `useForm`, `register`, `Controller`, `handleSubmit`, `formState`, `reset`
   and `zodResolver(schema)` are rewritten by the shim family (`shim_forms*.cpp`, spec section 10.4) into the
   library `Form`/`Field` of spec section 5, states and handler edits. The generated form binding of section
   5.2 does the rest, so the IR, validators and evaluator gain nothing and no JavaScript runs. Imports of
   `react-hook-form`, `@hookform/resolvers/zod` and `zod` join the shim coverage table; a name outside it is
   `TESSERA_SHIM_UNSUPPORTED`, a covered name in an unsupported form `TESSERA_FORMS_UNSUPPORTED`.
8. **The zod schema is read as data into `validators`.** The shim reads the `z.object` expression from the AST
   (the same subset and the same honest losses as decision 2; a dropped constraint is a
   `TESSERA_FORMS_SCHEMA` warning) and emits one string per rule in the Field's `validators`. This replaces the
   alternative this ADR rejected, so `SyncRule` gained what the strings need: `RuleKind::OneOf` with
   `options`, `code`/`message` overrides (a schema message needs no closure) and `skip_empty` (an optional
   field). The grammar is `numMin:N`, `numMax:N`, `oneOf:A|B`, `equalTo:FIELD` plus the modifiers
   `message:`, `code:` and `optional`. `import_zod_schema` and the runtime `FieldArray` are untouched.
9. **Form state flows through props, reset through a counter.** The Form binding reports `isDirty`,
   `isSubmitting`, `isSubmitted`, `isValid` and `submitCount` through payload callbacks (a `TextChangeEvent`
   whose `value` is "1"/"0" or a decimal; nothing runs during the first build) that set component states
   named as the author destructured them. A handler's `reset()` is `setKey(key + 1)` on the Form's
   `resetKey` prop, so no IR action was added. `validateOnSubmit` sets `require_touched_for_submit = false` (since ADR-165 the default, so the prop does nothing),
   which decision 5 left to the port. The submit handler's `data.x` reads a string state mirror kept by the
   Field's `onValidate` (which now also runs when the controller changes a value, for example on a reset).
10. **Errors are the Field's.** The Field renders the error, so a `{errors.x && ...}` block is removed and any
    other read of `errors` is refused. This is the option closest to the Field of section 5.1; a mirror of every
    error message would double the text.
11. **The codemod is the shim's own edit log.** `tessera_codegen --codemod-forms` records a text edit for each
    AST change the shim makes and applies them to the source, so the compile-time lowering and the migration
    cannot disagree, and the rest of the file is kept byte for byte. A source that overlaps itself or uses an
    unsupported form is refused with the shim's diagnostics and rewritten not at all.
12. **port-check.** `react-hook-form`, `zod` and `@hookform/resolvers` are now class B; the unsupported members
    (`useFieldArray`, ...) are named by the coverage table.

Open questions decided here for the owner to confirm: the `TextChangeEvent` carrier for flag callbacks (a
dedicated payload record would remove the string encoding), the removal of error blocks instead of mirroring
them, `mode` ignored with a warning, and `reset()` without arguments only.

## Follow-up

Landed for #1532: `watch`/`getValues`/`useWatch`, `setValue`, `trigger`, `reset(values)`, typed values, fractional
zod bounds, checkbox and select. They add no IR kind: component state drives the library components through
`formValue`/`triggerKey` (`Field`) and `resetValues`/`validateKey` (`Form`), which the generated binding and the
preview session both apply.

Open: `useFieldArray` list-editor lowering and `FieldArray` integration in the generated `Form`; radio, range, file
and date controls.
