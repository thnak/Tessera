# ADR-115: `useMutation` from TSX: a keyed-invalidating write through a service method, state cells for pending and error, a provider seam over `Mutation`

- Status: Implemented
- Date: 2026-12-09
- Area: app-framework
- Issues: #1525
- Evidence: [mutation_lowering.cpp](../src/compiler/lowering/src/mutation_lowering.cpp), [mutation.cpp](../src/compiler/rules/src/mutation.cpp) and [appfw_data_layer_mutation_tests.cpp](../tests/unit/appfw_data_layer_mutation_tests.cpp) implement `useMutation`.
- Related: [ADR-075](ADR-075-fetch-shim-and-query-layer.md) (section 3 named the form),
  [ADR-108](ADR-108-typed-data-layer-runtime.md) (`Mutation`, `QueryClient`), [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md)
  (`useResource`, the pattern this follows), [ADR-050](ADR-050/README.md) (services),
  [ADR-104](ADR-104-timers-and-async-in-effects.md) (inline callbacks lowered after the body pass),
  [query-v1](../docs/specs/query-v1.md) section 3, [ir-v1](../docs/specs/ir-v1.md) (`mutations`, `mutate`)
- Terms: a **mutation** is a write through a declared service method; a **provider** is a service that
  implements `mutate`/`invalidate` for generated components (the way a `ResourceProvider` serves reads).
- History: Proposed (2026-12-09). Issue #1525 (the `useMutation` slice of [ADR-108](ADR-108-typed-data-layer-runtime.md)).

## Context

ADR-075 section 3 said `useMutation({ mutationFn, onSuccess })` returns `mutate`, `isPending` and
`error`, and that invalidation lists are declared. ADR-108 shipped the runtime (`Mutation`: status,
double-submit dedupe, keyed invalidation) and left the TSX surface open. The rules that bound the
design: no JS runtime, no inferred invalidation, the data path is a declared service method (never a
URL in a component), and everything a binding reads must be a dirty-tracked cell.

## Decision

1. **Surface.** `const save = useMutation(api.saveItem, { onSuccess, onError, invalidates })`: the first
   argument is a method of a `useService` binding (as for `useResource`), the options object is
   optional. `onSuccess`/`onError` are parameterless arrows made of setter, dispatch, service and
   `mutate` calls (an inline handler, so no `bind::` region); `invalidates` is an array of
   `useResource` bindings declared above. The tanstack `{ mutationFn }` single-object form, retry,
   optimistic updates and every other option are diagnostics that name this form
   (ADR-075 coverage table). This deviates from ADR-075's spelling of the first argument only; the
   observable behavior (`mutate`, `isPending`, `error`) is the same.
2. **Reads are state.** The lowering adds three ordinary state cells per mutation
   (`mut_<name>_pending` bool, `_failed` bool, `_error` string) and resolves `save.isPending`,
   `save.isError` and `save.error` to them. Bindings, dirty bits, effect dependencies and the
   evaluator need no new reference kind. `error` is the failure code (`http_422`, a `NetErrorKind`
   name, or a runtime code such as `service_unavailable`).
3. **`mutate` is an action.** `save.mutate(a, b)` lowers to a `mutate` action targeting `mut::<name>`;
   its arguments are the service method's parameters in manifest order, checked for count by the
   analyzer and the validator. It is a side effect (handler or effect only, never while rendering).
4. **IR.** `Component.mutations[]` (`id`, `service`, `method`, `params`, the three state ids, the
   two handler ids, `invalidates` as `res::` ids); additive and omitted when empty. The validator
   checks every reference so codegen guesses nothing.
5. **Runtime seam.** Generated code holds one `ui::pending::MutationCell` per mutation (in-flight
   guard only) and calls a service through an optional `mutate(method, args, done)`, `args` being the
   canonical `ResourceKey` encoding of the call (one field per manifest parameter); a service
   without it completes as `mutation_unavailable`, a component that never attached the service as
   `service_unavailable`: both fail closed instead of staying pending. After success the declared
   `onSuccess` handler runs, then `invalidate(<resource method>)` is called on the resource's
   service for each `invalidates` entry (ADR-108 order). A completion after `reset()` or after the
   component is destroyed is dropped by the cell's shared flag.
6. **`tessera::appfw::MutationPort`** implements both service members over `QueryClient`: one
   `Mutation` per registered method (dedupe, `http_<status>` codes, the spec's matchers), a request
   builder that decodes the argument key, and `set_invalidation(read_method, QueryMatcher)`.

## Consequences

- One tested C++ API from `QueryClient`/`Mutation` to a generated component; a Studio mock supplies a
  `MutationProvider` the way it supplies a `ResourceProvider`.
- Cost per mutation: three state cells (each with a dirty bit), one small heap block (the cell's
  shared flag) per component; no work per frame.
- The argument key has a fixed capacity (`ResourceKey::kCapacity`); a larger call completes as
  `arguments_too_large` rather than truncating.

## Not in this slice

1. `useQuery` (analyzer rule, IR, lowering): the read half. `useResource` is its suspending form and
   already covers a keyed read through a service; the `useQuery` spelling (`isFetching`, `refetch`,
   `staleTime`, `enabled`) needs the `QueryPolicy` carried through the manifest.
2. A type check of `mutate` arguments against the manifest parameter types (the count is checked;
   the C++ call fails to compile on a wrong scalar type).
3. `mutate` results (`data`), `isSuccess`, `reset()`, optimistic updates, retry/backoff.
4. The constrained raw `fetch` chain and `json<T>()` decoder generation (ADR-108 slice list item 1).
