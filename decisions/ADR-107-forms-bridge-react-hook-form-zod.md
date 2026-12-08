# ADR-107: react-hook-form and zod bridge for forms

- Status: Accepted
- Date: 2026-12-08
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

- A new `RuleKind::OneOf/Email/Regex`: rejected for this slice to keep the generated-code rule
  encoding (`SyncRule` records in codegen) unchanged; revisit when the lowering needs them as data.
- A JS-side shim (zod subset in an embedded interpreter): rejected, no JS in production (ADR-058).
- Class B in port-check now: rejected, no shim exists yet.

## Follow-up

Lowering of `useForm/register/Controller/useFieldArray` and a codemod; `FieldArray` list-editor
binding in the generated `Form`; `watch`, `trigger`, `mode`; typed values; float ranges.
