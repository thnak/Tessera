## Summary

- `<form onSubmit={...}>` lowers onto the library `Form` (library_lowering row; `onSubmit` is the payload-free callback prop; `action`/`method`/`noValidate`/`name` are rejected with the reason).
- `<button type="submit"|"reset">` lowers to a Button whose click is the new IR action `form::submit` / `form::reset` (IR validator accepts it on Button `onClick` only). Codegen resolves it to the nearest enclosing `Form` instance and binds a click adapter to `submit_form_N()` or the new generated `reset_form_N()` (controller `reset()`, errors hidden, report cleared, Fields repainted). A submit/reset button outside a form is a codegen error; `onClick` beside `type=submit|reset` is `TESSERA_IR_UNSUPPORTED` in either attribute order; any other `type` is `HTML_ATTR`.
- Design note on native `name`/`required` mapping to `Field` (forms spec 5.3): explicit `<Field>` in this slice; the synthesized-Field follow-up is #1140.
- Docs: forms spec 5.3, html-aliases 3.1/3.8/5, react-compat, ir-v1 events row. Goldens regenerated (schema typings, FormPage).

## Verification

- Linux (box thnak-server, GCC 15, -Werror, Release): 173 forms/lowering/codegen/schema/ir/corpus/jsx/analysis ctest cases pass, including new lowering_tag_controls cases, forms_form_codegen (button outside a Form), forms_codegen_runtime (submit click focuses/reports/runs onSubmit, reset click restores seeds), schema and schema_golden.
- `python -B scripts/gates.py --quiet`: 15/15. clang-format 22.1.3 on changed C++.

Refs #1134, #1042. Follow-up: #1140.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
