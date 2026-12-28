# ADR-157: A built-in `Result<T>` with four statuses, read by an exhaustive `match`

- Status: Accepted
- Date: 2026-12-28
- Area: compiler
- Issues: none
- Evidence: owner decision, 2026-12-28 (`match`, four statuses, `useMutation` included); the IR type list in [ir-v1](../docs/specs/ir-v1.md) section 2 has no variant type, and [openapi-services-v1](../docs/specs/openapi-services-v1.md) rejects `oneOf` for that reason.
- Amends: ADR-115, ADR-124
- Related: [ADR-075](ADR-075-fetch-shim-and-query-layer.md), [ADR-115](ADR-115-use-mutation.md), [ADR-124](ADR-124-promise-style-handler-apis.md), [ADR-156](ADR-156-data-grid-editing.md); spec [result-v1](../docs/specs/result-v1.md).

## Context

The owner wants Tessera's own result pattern for `save`, with compiler support. A save has answers a UI
must treat differently (done, fix your input, someone else changed it, it failed), and a promise's
`then` and `catch` only separate two.

## Decision

1. `Result<T>` is a built-in type with the statuses `ok`, `invalid`, `conflict` and `failed`.
2. TSX reads it with `match`, naming all four. A result that is not matched does not compile.
3. It lives only between the awaited call and the `match`: never in state, props or render.
4. A matched call needs no `.catch`; an exception becomes `failed`. This amends ADR-124's error route rule.
5. The IR gains one type and one action; no general union types.
6. `useMutation` accepts a result method through a required `onResult` handler. This amends ADR-115.

## Consequences

- A forgotten failure or conflict is a build error.
- A service that returns results is written against a Tessera type.
- General unions stay unsupported.

## Alternatives

- General discriminated unions. Rejected for now: a much larger change to types, narrowing and codegen.
- `std::expected` mapped to `then`/`catch`. Rejected: invalid and conflict would be error codes the compiler cannot check.
- Field checks such as `if (result.status === "ok")`. Deferred: it needs narrowing to make `result.value` safe.
