# ADR-108: The typed data layer: queries, mutations and interceptors over `HttpService` and `DataStore`

- Status: Implemented
- Date: 2026-12-08
- Area: app-framework
- Issues: #1525
- Evidence: [query_client.cpp](../src/appfw/query_client.cpp), [query_mutation.cpp](../src/appfw/query_mutation.cpp) and [http_interceptors.cpp](../src/appfw/http_interceptors.cpp) implement the typed data layer runtime; TSX follow-ups are listed in the ADR.
- Related: [ADR-075](ADR-075-fetch-shim-and-query-layer.md), [ADR-050](ADR-050/README.md) (services),
  [ADR-052](ADR-052-networking-platform-stacks.md), [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md)
  (`useResource`), [ADR-040](ADR-040-generated-base-and-developer-class.md),
  [async-data-v1](../docs/specs/async-data-v1.md), [networking-v1](../docs/specs/networking-v1.md),
  [query-v1](../docs/specs/query-v1.md) (the normative API of this ADR)
- Terms: a **query** is a keyed, typed, cached read; a **mutation** is a keyed-invalidating write; an
  **interceptor** is a function applied to every request through one `HttpService`.
- History: Proposed (2026-12-08). Implements the runtime half of [ADR-075](ADR-075-fetch-shim-and-query-layer.md) (issue #1525); the TSX surface is the remaining slices below.

## Context

ADR-075 fixed the shape (a `fetch` shim and a `tessera/query` package over one HTTP service and the
existing data store) and left it with no code. A TSX port of a real admin app needs four things
first: lists of records and nullable values as query data, a mutation that invalidates declared
keys, request interceptors (`Accept-Language`, `Bearer`, a 401 refresh) and a refetch interval.
All four are runtime behavior that the compiler lowers onto; none needs the analyzer to exist first,
and building them first makes the lowering target concrete and testable with `ManualClock` and
`FakeNet`.

## Decision

1. **A C++ runtime layer in `tessera_appfw_net`**, three types, no new dependency:
   `QueryClient` (`query_client.hpp`), `Mutation` (`query_mutation.hpp`) and
   `InterceptedHttpService` (`http_interceptors.hpp`). They sit on `HttpService::submit` and
   `runtime::DataStore`; there is no second cache, no second HTTP path.
2. **Typed data is whatever the decoder returns.** `QuerySpec<T>` takes a `decode` from a 2xx
   `NetResponse` to `std::expected<T, DataError>`. `T` is a scalar, a record, a
   `std::vector<Record>` (list of records) or a `std::optional<Record>` (nullable data); the store
   keeps an immutable `shared_ptr<const T>`. "Loaded but null" is a published value, distinct from
   `Idle`. The compiler generates the decoder per record type (ADR-075 section 2); this ADR fixes the
   seam it generates against.
3. **Failures are values and keep data.** A 4xx/5xx is `http_<status>`, a transport failure carries the
   `NetErrorKind` name, a decoder rejection carries its own code. The previous value stays
   published in every case; `Refreshing` keeps data.
4. **Scope is mandatory**, as ADR-075 requires: a query key or an invalidation matcher without a
   type and scope is an error value (`missing_scope`), never a default.
5. **Mutations** have their own state (`Idle/Pending/Success/Error`), refuse a second call while
   pending (double submit is deduped), run `on_success`, then invalidate the declared matchers in
   order. An observed query refetches at once; an unobserved one is marked stale and revalidates on
   its next activation even when its stale time has not elapsed. A reset or the owner's destruction
   cancels the request and bumps an epoch, so no callback runs after the owner is gone.
6. **Refetch interval** is a `TimerQueue` one-shot re-armed after each fetch settles, only while the
   query has an observer. An idle app parks on the deadline; a slow server never sees overlapping
   polls; deactivation removes the timer.
7. **Interceptors** are a wrapper service. Request interceptors run in order before every attempt;
   a configured refresh function runs once for any number of concurrent 401s (single-flight), each
   waiting request is retried once with the interceptors re-applied, and a failed refresh or a second
   401 delivers the 401 unchanged. A cancelled waiting request resolves as `cancelled` on the queue.
8. **Raw `fetch` in effects stays constrained** (issue #1525, ADR-075 section 2): only a URL literal or
   template rooted at a base URL declared in `tessera.json`, the result typed through a declared
   record (no `any`), no `Response` handling beyond `.json()` and the status, cancellation by the
   effect scope; anything else is a diagnostic naming the service or query form. This ADR does not
   change those rules; the analyzer slice implements them.

## Consequences

- The lowering target of `useQuery`, `useMutation` and a constrained `fetch` is one tested C++ API;
  a Studio mock substitutes the `HttpService` as ADR-075 says.
- `send()` of the interceptor wrapper applies request interceptors only; the refresh is a
  `submit`-path feature, which is what the layer uses.
- Cost: one entry per registered query (a few hundred bytes plus its closures) and no work per frame;
  all timing is timer deadlines.

## Remaining slices (not in this ADR's first commit)

1. TSX. **Done (issue #1525, slice 3):** `useMutation` (analyzer rules, IR `mutations[]`, `mutate` action,
   codegen, `MutationProvider` seam and `appfw::MutationPort`), see [ADR-115](ADR-115-use-mutation.md).
   **Done (issue #1525, slice 1):** `useResource` publishing a list of records, a record or an
   optional record to the view: the analyzer records the method's return type, lowering keeps it as
   `Resource.type` when it is a scalar or a declared record (alone or in `list<>`/`optional<>`),
   the validator member-checks `res::x.data.field`, `ResourceState` carries a typed in-place value
   (`StoreResource::value<T>`, `FakeResource::resolve_value`), and codegen emits a `res_<name>_data()`
   accessor that list templates, field reads and effect deps use (`codegen_resource_data_tsx`,
   `lowering_resource`). **Done (slice 2, `useQuery` read side):** a shim rewrite onto `useResource` with the scope-checked `queryKey` form, the `isPending`/`isFetching`/`isError` reads and a diagnostic for every option not built (query-v1.md section 4.1; `shim_query`).
   **Done (ADR-075 section 2):** the `fetch` chain with the base-URL check and generated `json<T>()`
   decoders (query-v1.md section 5, `codegen_fetch_tsx_runtime`).
2. OpenAPI to services-manifest generator (issue slice 3).
3. Optimistic updates, offline queue, retry/backoff policy, pagination keys (async-data-v1 sections 3-5).

## Questions for the owner

1. The test suite lives in `src/appfw/CMakeLists.txt` next to `appfw_net_tests` (the module's
   convention); move it to `tests/unit/CMakeLists.txt` if you prefer one registry.
2. Should an observed query also revalidate on reconnect and window focus (react-query defaults)?
   Left off: it needs the offline signal of async-data-v1 section 5.
