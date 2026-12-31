# Forms bridge v1: react-hook-form and zod (ADR-107, #1532)

Section 10 of [forms-and-validation-v1.md](forms-and-validation-v1.md); it keeps that section
numbering. "Section 5" and the other low numbers below are sections of that file.

## 10. The mapping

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

`FormSession::begin_submit()` runs `Form::submit()`, which validates every field regardless of touch,
as react-hook-form does.

### 10.1 Schema import (subset)

`import_zod_schema` scans the text of a `z.object({...})` expression. Supported:

| zod | Rule matrix | Notes |
|---|---|---|
| `z.coerce.string()` / `.number()` | as the plain type | a form value is a string already |
| `z.string().min(1)` / `.nonempty()` | `Required` | `min(n>1)` is `MinLength`; `max(n)` `MaxLength`; `length(n)` both |
| `z.string().email()/.url()/.uuid()` | `Pattern` glob, code `email`/`url`/`uuid` | shape check, deliberately looser than the zod regex |
| `.regex(/^AB-.*$/)` | `Pattern` | only anchors, literals, `.`, `.*`, `.+`; flags other than `u`, classes, groups: dropped |
| `.startsWith/.endsWith/.includes(lit)` | `Pattern` | literal must not contain `*` or `?` |
| `z.number().int().min/max/gt/gte/lt/lte/positive/...` | `NumericRange` | a fractional bound rounds inward (`.int().min(1.5)` is >= 2) |
| `z.number().min/max/gt/gte/lt/lte/positive/...` without `.int()` | `DecimalRange` | takes "2.5"; `gt`/`lt` exclude the bound; no exponent, hex or `Infinity` |
| `z.enum([...])`, `z.literal("x")` | `Custom` one-of (code `enum`) | at most 32 values |
| `z.boolean()`, `z.literal(true)` | none, `Required` | |
| `.optional()/.nullable()/.nullish()` | rules skip an empty value | `Required` is dropped |
| `.default(x)` | initial value | literals only |
| `z.object({...})` nested | dotted field names (`billing.city`) | depth <= 8 |
| `.refine((d) => d.a === d.b)` on an object | `EqualTo` on the later field | any other refine/superRefine/transform is dropped |
| `z.array(...).min/max/length/nonempty` | `SchemaArray` -> `FieldArray` | primitive element = column `value` |
| second argument message (string or `{message}`) | issue message | the code stays the matrix code |

- Anything else (`z.date`, `union`, unknown methods, non-glob regex, more than 8 rules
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
`move`, `swap` and `update` (writes one row's values) keep the keys, so state follows the row.
`replace(rows)` makes new rows and keeps the baseline. Removing below `min_rows` is allowed and
reported as `ArrayIssue::TooFew`; the UI gates it. `dirty()` compares row keys and order with the
baseline set at construction or `reset_to(rows)`; `reset_to` is atomic (a bad row leaves the old
rows) and assigns fresh keys; `reset()` restores the baseline rows, also under fresh keys, so
nothing bound to a removed row can be matched again.

In TSX the model is the library `FieldArray` with a render function
([ADR-165](../../decisions/ADR-165-field-arrays.md), sample
[`samples/field-array`](../../samples/field-array/)). Implemented: `append`, `insert`, `remove`,
`length`, submit validation of the rows, `reset`, and `data.<array>` in the submit handler, in
generated apps and the preview.

### 10.3 Not done

The `useFieldArray` hook of react-hook-form (shim and codemod), the `prepend`, `move`, `swap`,
`update` and `replace` methods of the render function, focus on `append`, the arrays in
`isDirty`/`isValid`, a schema's `min`/`max` message, `useWatch` of an array, `watch` without a literal field name, `setFocus`, `mode`/`reValidateMode` (accepted and ignored with a
warning: the generated form validates on blur and submit), async handlers and async zod refinements,
`FormProvider`/`useFormContext`, `register` on a radio, range, file, date or time input, the boolean result of
`trigger`, and a typed value of `z.infer<typeof schema>` itself (it is accepted as a name only).

### 10.4 The front-end lowering (shim) and the codemod

The forms shim (`src/compiler/analyzer/src/shim_forms*.cpp`) is a pass of the shim family
([`router-shim-v1.md`](router-shim-v1.md)): `react-hook-form`, `@hookform/resolvers/zod` and `zod` imports are
checked against a coverage table and the covered forms are rewritten into the subset code of section 5, so no IR
kind is added and no JavaScript runs. A name outside the table is `TESSERA_SHIM_UNSUPPORTED`; a covered name used
in a form outside it is `TESSERA_FORMS_UNSUPPORTED` with the accepted form in the suggestion.

| react-hook-form / zod | Lowered to | Notes |
|---|---|---|
| `const { register, handleSubmit, reset, control, formState: { errors, isDirty, ... } } = useForm({ resolver, defaultValues })` | states and a `Form` | destructured only; `formState` members: `errors`, `isDirty`, `isSubmitting`, `isSubmitted`, `isValid`, `submitCount` |
| `<form onSubmit={handleSubmit(fn)}>` | `<Form initial onSubmit={fn} ...>` | `initial` lists the registered fields in JSX order, seeded from `defaultValues` (else the schema `.default`, else empty); other `<form>` attributes move to a `View` inside |
| `<input {...register("a", opts)} />`, `<textarea>` | `<Field name="a" validators={[...]}>` around the input | `opts`: `required`, `minLength`, `maxLength`, `min`, `max` (number or `{ value, message }`), `valueAsNumber`; others warn and are dropped |
| `<input type="checkbox" {...register("a")} />` | a Field around the `Checkbox` | `formValue` is `"true"`/`"false"`; `required` becomes `oneOf:true`; the file imports `Checkbox` from `tessera-ui/Checkbox`, which needs the library stylesheet to have a size |
| `<select {...register("a")}>` | a Field around the `HtmlSelect` | needs a `defaultValues` entry; the file imports `HtmlSelect` from `tessera-ui/HtmlSelect` |
| `<Controller name control render={({ field }) => <input {...field} />} />` | the same Field | `field.*` attributes are removed; `rules` is the `opts` object; only a text widget |
| `{errors.a && <p>{errors.a.message}</p>}` | removed | the Field renders its own error; `errors` anywhere else is refused |
| `isDirty`, `isSubmitting`, `isSubmitted`, `isValid`, `submitCount` | states of the same names | set by the Form's `on...` callback props (section 5.2); never during the first build |
| `watch("a")`, `getValues("a")` | the same mirror state `data.a` reads | one literal field name, registered by an input |
| `reset()` in a handler or a handler prop | `setTsrFormResetKey(tsrFormResetKey + 1)` | the Form resets on a changed `resetKey`, which restores the defaults and clears touched, dirty, issues, `isSubmitted` and `submitCount` |
| `reset({ a: x })` (an object literal of registered fields) | `setTsrFormResetValues([...])`, then the reset key | the Form's `resetValues` become the new defaults at that reset |
| `setValue("a", x)` | the mirror state `tsrValue_a` | the Field's `formValue` writes it into the controller; the options argument is ignored with a warning |
| `trigger("a")`, `trigger()` | a counter: the Field's `triggerKey`, the Form's `validateKey` | statement position only |
| `useWatch({ control, name: "a" })` | the same mirror state `watch("a")` reads | one literal field name |
| `data.a` (also `data.a.b`, or a destructured parameter) in the `handleSubmit` handler | a string state `tsrValue_a`, read through `parseIntOr(..., 0)` for an int field, `parseFloatOr(..., 0.0)` for a decimal one and `=== "true"` for a boolean one | the mirror is set by the Field's `onValidate` on every edit and on a reset; `data` as a whole is refused |
| `z.object({...})` of `zodResolver(schema)` | each field's `validators` | the const must be in the same file and is removed |

The zod subset is that of section 10.1, spelled as the `validators` entries of section 5.2: `min(1)` is `required`,
`min(n)`/`max(n)`/`length(n)` are `minLength`/`maxLength`, `email`/`url`/`uuid` are `pattern:` globs with their
messages, `startsWith`/`endsWith`/`includes` globs, `z.number().int()` bounds (`min`, `max`, `gt`, `gte`, `lt`,
`lte`, `positive`, `negative`, `nonnegative`, `nonpositive`) are `numMin`/`numMax`, the same bounds without
`.int()` are `decMin`/`decMax`/`decGt`/`decLt` (`decimal` with no bound), `z.enum`/`z.literal` is `oneOf`,
`.optional()`/`.nullable()`/`.nullish()`/`.default(x)` add `optional`, a nested `z.object` flattens to dotted names, and
`.refine((d) => d.a === d.b, { path: ["b"], message })` is `equalTo:a` on `b`. A second argument (string or
`{ message }`) is the `message:` of the rule. What the matrix cannot say (`regex`, unions, transforms, other
refinements) is a `TESSERA_FORMS_SCHEMA` warning naming the field and the method: the
constraint is dropped and checked on the server only, never kept as a no-op.

Behavior differences to know when porting: the Field renders the error text itself; `isSubmitting` is true only
while an async validator is pending (the submit handler is synchronous); validation timing is blur plus submit
whatever `mode` says; a submit validates every field, as react-hook-form does. State updates of
one handler are batched, so after `setValue("a", x)` the same handler's `getValues("a")` reads the old value, and a
`reset()` that follows keeps `x`. A value that `reset(values)` copies from a source that is not secret is not marked
secret (ADR-164); `setValue` into a secure Field marks its source.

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
rule family, a valid submit, `reset`, the `formState` flags, a checkbox, a select, `setValue`, `trigger`,
`reset(values)`). The preview session runs the same bindings (`scene_form_drive`). The test dispatches `TextChange` itself because the form
binding owns the widget's value, so the widget has no text runtime for TestApp's `type_text` (EditText) path to drive.
