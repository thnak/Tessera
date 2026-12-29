# ADR-162: Callback props with several scalar parameters

- Status: Accepted
- Date: 2026-12-29
- Area: compiler
- Issues: #1533
- Evidence: [component-model-v1.md](../docs/specs/component-model-v1.md) section 3 (one parameter today).
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md), [ADR-111](ADR-111-handler-language-gaps.md)

## Context

A callback prop takes no parameter or one: `(v: int) => void` or a payload record. React code
passes two or more (`onSelect(id, index)`, `onChange(row, column, value)`), and a port must
reshape each such component. A prop typed `(id: string, index: int) => void` is
`TESSERA_IR_UNSUPPORTED` today.

## Decision

1. **IR type.** A callback prop may be `callback<T1,...,Tn>`, spelled like the existing
   `handler<...>` context type, with 2 to 4 parameters of `int`, `float`, `double`, `bool` or
   `string`. Payload records stay single-parameter. `irVersion` stays 1: the form is additive.
2. **Call.** `callProp` keeps `value` for one parameter, so existing IR and goldens do not change,
   and carries `args` (as `callContext` does) for two or more. The validator requires one pure
   expression per parameter and refuses a literal of another type; any other mismatch fails when
   the generated C++ is compiled.
3. **Generated code.** The member is `std::function<void(int, std::string_view)>` and the like. No
   allocation per call, as today.
4. **Caller.** The handler declares a prefix of the parameters, each annotated with its type, as
   TypeScript lets a callback take fewer arguments than it is given. A declared handler with that
   signature may be named directly. Forwarding a callback prop requires the same type.
5. **Unchanged.** Intrinsic element handlers keep their one typed event object.

## Consequences

- Touches prop type lowering, `callProp` lowering, the IR validator, the evaluator, the preview
  and the codegen prop, call and binding emitters, so it lands as one change.
- The developer-owned class sees a new `std::function` signature only on props that declare it.

## Alternatives

- One record argument (`onPick({ id, index })`): no new IR form, but every call site and caller
  changes shape, which is the porting cost this is meant to remove.
- Unlimited or record parameters: no case seen needs them, and each widens the binding matrix.
