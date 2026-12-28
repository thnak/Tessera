# Result v1: one result type for operations, and its compiler support

Status: accepted with [ADR-157](../../decisions/ADR-157-result-type.md) (owner, 2026-12-28); **nothing here is
implemented**.
It adds a built-in type to the TSX subset ([`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md)), the IR
([`ir-v1.md`](ir-v1.md)) and the services manifest ([`services-manifest-v1.md`](services-manifest-v1.md)).
It does **not** add general union or variant types.

## 1. The type

A `Result<T>` is the answer of an operation the user waits for, such as a save.

| Status | Carries | Meaning |
|---|---|---|
| `ok` | `T` | Done; the value is what the server now holds |
| `invalid` | `ResultIssue[]` (`field`, `code`, `message`, `severity`) | Refused; the user can fix the input |
| `conflict` | `T`, the server's current value | Someone else changed it first |
| `failed` | `ResultError` (`code`, `message`) | It did not work: transport, server or an exception |

Cancellation is not a status: a cancelled run delivers nothing ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md)).
`T` is a scalar, a declared record, a list of records or `void`.

```cpp
// include/tessera/runtime/result.hpp
enum class ResultStatus : std::uint8_t { Ok, Invalid, Conflict, Failed };

template<typename T> class Result {
public:
    static Result ok(T value);
    static Result invalid(std::vector<ResultIssue> issues);
    static Result conflict(T current);
    static Result failed(DataError error);

    ResultStatus status() const noexcept;
    const T* value() const noexcept;    // ok only
    const T* current() const noexcept;  // conflict only
    std::span<const ResultIssue> issues() const noexcept;
    const DataError* error() const noexcept;
};
```

`Result<void>` has the same statuses and no values. `std::expected` stays the error type inside C++
([`error-model-v1.md`](error-model-v1.md)); `Result` is for an answer that reaches the UI.

## 2. TSX surface

A service method declares it in the manifest:

```json
{ "name": "saveOrder", "async": true, "returns": "result<Order>",
  "params": [{ "name": "id", "type": "int" }, { "name": "name", "type": "string" }] }
```

The handler reads it with `match`, which names all four statuses:

```tsx
const save = async () => {
  const result = await api.saveOrder(id, draft);
  result.match({
    ok: (order) => setName(order.name),
    invalid: (issues) => setIssues(issues),
    conflict: (current) => setServerName(current.name),
    failed: (error) => setMessage(error.message),
  });
};
```

The chain form `api.saveOrder(id, draft).then(r => r.match({ ... }))` is the same.

| Id | Rule |
|---|---|
| RS1 | A `Result` MUST be matched exactly once, in the handler or effect that received it. Discarding it is an error. |
| RS2 | `match` takes an object literal with exactly `ok`, `invalid`, `conflict` and `failed`. There is no default arm. |
| RS3 | An arm is an arrow with at most one parameter (none for `ok` and `conflict` of `result<void>`). Its body follows the handler statement rules and holds no `await`. |
| RS4 | A `Result` is not stored, passed on, returned or read in render. An arm copies what it needs into state. |
| RS5 | A matched call needs no `.catch` or `try`: the `failed` arm is its error route. An exception out of the method becomes `failed` at the service boundary. |

### 2.1 `useMutation`

A mutation of a result method takes one `onResult` handler, whose body is the `match`:

```tsx
const save = useMutation(api.saveOrder, {
  onResult: (result) => result.match({ ok: ..., invalid: ..., conflict: ..., failed: ... }),
  invalidates: [orders],
});
save.mutate(id, draft);
```

| Id | Rule |
|---|---|
| RM1 | `onResult` is required and replaces `onSuccess` and `onError`, which are errors on a result method. |
| RM2 | `save.isPending` is unchanged. `save.isError` is true only for `failed`, and `save.error` is its code. |
| RM3 | `invalidates` runs after `ok` and after `conflict`, because both mean cached reads are old. |
| RM4 | A `mutate` refused because one is pending produces no result. A result after `reset()` or unmount is dropped. |

The provider seam reports only success or an error code today (`MutationDone`), so it needs a typed
result path ([ADR-115](../../decisions/ADR-115-use-mutation.md)).

## 3. Compiler design

| Stage | Change |
|---|---|
| Manifest (`compiler/services`, `manifest.cpp`) | Parse `result<T>` in `returns` only; anywhere else is a manifest type error |
| Generated `.d.ts` | `Result<T>` with `match`, so the editor's type check agrees |
| Analyzer | Accept `.match` on a local bound to a result call; check RS1 to RS4 |
| Lowering (`handler_service.cpp`, `handler_chain.cpp`) | Emit `matchResult` after the `await` |
| IR and validator | Type `result<T>` on an `await` action's `resultType`; the new action; built-in records `ResultIssue` and `ResultError` with their members |
| Codegen (async emitters) | `switch (result.status())` with one typed block per arm; no visitor, RTTI or allocation beyond the value itself |
| Evaluator | Unchanged: it already does not run awaited service calls, so no arm runs in preview |

The IR action, additive, with arms as action lists like `try` and `catch`:

```json
{ "kind": "matchResult", "target": "result",
  "arms": {
    "ok":       { "bind": "order",  "actions": [] },
    "invalid":  { "bind": "issues", "actions": [] },
    "conflict": { "bind": "current","actions": [] },
    "failed":   { "bind": "error",  "actions": [] } } }
```

A module without `result<...>` produces the same bytes as before, so `irVersion` stays 1.

| Code | When |
|---|---|
| `TESSERA_JSX_RESULT_UNHANDLED` | A result is discarded or never matched |
| `TESSERA_JSX_RESULT_ARMS` | An arm is missing, unknown or has the wrong shape |
| `TESSERA_JSX_RESULT_FORM` | A result is stored, passed on, matched twice or read in render; `onSuccess`, `onError` or a missing `onResult` on a result method |

## 4. Where it is used

[DataGrid editing](data-grid-editing-v1.md) takes it in C++: `save` answers `Result<SavedRow>` and
`validate_async` answers `Result<void>`, so a check that could not run is `failed`, not "valid".

## 5. Slices

1. `Result<T>` in C++ with tests; the grid editor uses it.
2. Manifest type, `.d.ts` and IR (type, action, validator).
3. Analyzer and lowering, with a fixture for each diagnostic.
4. Codegen and a runtime test that reaches all four arms, plus a thrown exception and a cancelled run.
5. `useMutation` with `onResult`: lowering, the provider seam and RM1 to RM4. It ships in the same release.

## 6. Decisions and open questions

Decided by the owner, 2026-12-28: `match` rather than `switch` narrowing; four statuses, with offline and
unauthorized as `failed` codes; `useMutation` supports result methods.

Open: how `MutationPort`, which works over HTTP, turns a response into `invalid` or `conflict` (which
status codes, what body).
