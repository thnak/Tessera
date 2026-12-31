# Query layer v1 (queries, mutations, interceptors)

Status: proposed with [ADR-108](../../decisions/ADR-108-typed-data-layer-runtime.md); the C++ runtime layer
is implemented; of the TSX surface, `useResource` data, `useMutation`, the `useQuery` read side and the
`fetch` chain of section 5 are. "V1" is the first-release scope
([AGENTS.md](../../AGENTS.md#non-negotiables), item 8). It realizes the runtime half of
[ADR-075](../../decisions/ADR-075-fetch-shim-and-query-layer.md) over
[`async-data-v1.md`](async-data-v1.md) (resource model, keys, mutations) and
[`networking-v1.md`](networking-v1.md) (`HttpService`, `NetClient`). Headers:
`include/tessera/appfw/query_client.hpp`, `query_mutation.hpp`, `query_types.hpp`,
`http_interceptors.hpp`.

Terms: **observer** = a mounted reader of a query (`activate` / `deactivate`). **Settle** = a fetch
ends with a value or an error.

## 1. Threading and cost

UI-thread objects: every call, and every callback the layer makes, runs on the thread that drains the
completion queue. Nothing blocks, sleeps or reads a wall clock; time is the injected `Clock`, deadlines
are `TimerQueue` one-shots. No work per frame. Late completions after a client is destroyed are dropped.

## 2. Queries

`QuerySpec<T>`: `key` (a `DataKey`, scope mandatory), `request()` (built at fetch time),
`decode(NetResponse)` to `std::expected<T, DataError>`, and a `QueryPolicy`.

| Rule | Behavior |
|---|---|
| Typed data | `T` is a scalar, a record, a `std::vector<Record>` or a `std::optional<Record>`; published as an immutable `shared_ptr<const T>` in the `DataStore`. `null` is a value (Success, empty), not `Idle`. |
| Registration | `add` returns a `QueryId`; the same key returns the same id (first spec wins, reference counted). An empty type or scope is `missing_scope`. |
| Fetch | `activate` fetches when the value is absent, in `Error`, invalidated or older than `stale_time_seconds`; the first fetch is `Loading`, later ones `Refreshing` (data kept). One fetch per key at a time; `refetch` ignores staleness and is deduped while in flight. |
| Cancellation | The store's fetch token is passed to `HttpService::submit`; a push (`DataStore::set`) or removal cancels the request and a late result never overwrites newer data. |
| Failures | 4xx/5xx: `http_<status>`. Transport: the `NetErrorKind` name (`offline`, `timeout`, ...). Decoder: the decoder's code (`decode` by convention). The previous value stays published. |
| Enabled | `enabled = false` fetches nothing and runs no timer; `set_enabled(true)` on an observed query fetches if needed. |
| Refetch interval | `refetch_interval_seconds > 0`: while observed, a one-shot is armed after each settle (interval measured from the end of a fetch, so polls never overlap); `deactivate` of the last observer removes it. A full timer queue is counted (`timer_refusals`), never an error. |
| Invalidation | `invalidate(QueryMatcher)` marks matching queries stale; observed ones refetch now, others on next activation regardless of stale time; an invalidation during a flight refetches once it settles. |

## 3. Mutations

`QueryClient::make_mutation(MutationSpec)` returns a `Mutation`; `MutationSpec` carries `on_success`,
`on_error` and `invalidates` (`QueryMatcher` list; type and scope mandatory, an empty `params_hash`
matches every parameter set).

- `mutate(NetRequest)` is refused while a call is pending (double submit deduped); state is
  `Idle`, `Pending`, `Success` or `Error` with `http_status`, `error` and a completion count.
- Success is a 2xx: `on_success` runs, then each matcher invalidates in declaration order. A failure runs
  `on_error` and invalidates nothing.
- `reset()` and destruction cancel the request and bump an epoch; a late result is ignored, and no
  callback runs after the owner is gone.
- TSX (ADR-115, issue #1525): `useMutation(api.method, { onSuccess, onError, invalidates })` lowers onto
  this layer through the provider seam. `tessera::appfw::MutationPort` (`query_mutation_port.hpp`) is the
  service-side half: `add(method, request_builder, spec)` registers one `Mutation` per method (the builder
  decodes the canonical argument key; a failed decode completes as `invalid_arguments`, an unknown method
  as `unknown_mutation`, a call while pending as `busy`), `mutate(method, args, done)` completes once
  with `true` or a failure code (`http_<status>`, a `NetErrorKind` name), and
  `set_invalidation(read_method, QueryMatcher)` backs `invalidate(read_method)`, which a component
  calls for each `invalidates` entry after `onSuccess`. The component side is
  `ui::pending::MutationCell` (`tessera/ui/pending/mutation_cell.hpp`): double submit is refused, a
  completion after `reset()` or after the owner is gone is dropped.
- Not in this slice: optimistic patches and rollback, an offline queue, a conflict policy beyond
  server-wins ([`async-data-v1.md`](async-data-v1.md) sections 4 and 5).

## 4. Interceptors

`InterceptedHttpService(inner, completions, InterceptorConfig)` is an `HttpService`:

- `request` interceptors (`void(NetRequest&)`) run in order before every attempt: `Accept-Language`,
  `Authorization: Bearer` read at send time, a tenant header.
- `refresh` (`void(done)`) with `refresh_status` (default 401): a matching response parks the request;
  the function runs once for all concurrent waiters (single-flight) and calls `done(true|false)` from
  anywhere (delivery is posted through the queue). On `true` each waiter is re-sent once with the
  interceptors re-applied; on `false`, a second 401, or a non-matching status the response is delivered
  unchanged. A waiting request cancelled by its token or `cancel(ticket)` resolves as `cancelled` on the
  queue and is never retried.
- `send()` applies request interceptors only; the refresh path is `submit`.

## 4.1 `useQuery` from TSX (read side, issue #1525)

`useQuery` is a compile-time rewrite onto `useResource` ([`pending-ui-v1.md`](pending-ui-v1.md) section 3), not a second cache:
`const q = useQuery({ queryKey: ["feed", tenant, query], queryFn: () => api.loadFeed(query) });` becomes
`useResource(api.loadFeed, query)`. Import it from `"tessera"` like the timer sugar.

| Form | Rule |
|---|---|
| `queryKey` | `["type", scope, ...params]`: a literal type name and at least one scope part (the user or tenant, ADR-075 section 3), all pure values; anything else is `TESSERA_SHIM_FORM`. It is checked and then dropped: the resource identity is the method and its arguments |
| `queryFn` | `() => service.method(arg)`, an expression body calling a method of a `useService` interface with at most one pure argument (none gives an empty key). A URL, a `fetch` chain, a block body or a second argument is `TESSERA_SHIM_FORM` / `TESSERA_SHIM_UNSUPPORTED`; for several arguments use `useResource` with a key record |
| Reads | `q.data`, `q.error`, `q.status` are the resource's; `q.isPending` is `status === "loading"`, `q.isFetching` is loading or refreshing, `q.isError` is `error !== ""`; any other member (`refetch`, `isSuccess`, ...) is `TESSERA_SHIM_UNSUPPORTED` |
| Options | `staleTime`, `enabled`, `refetchInterval`, `select`, `suspense` are not built (`TESSERA_SHIM_UNSUPPORTED`); the provider behind the service decides staleness (it can be a `QueryClient`-backed `ResourceProvider`) |

Tests: `shim_query` (front end to the IR `resources` entry and every diagnostic). Typed `.data` of a list, record or optional comes
from the `useResource` slice ([ADR-108](../../decisions/ADR-108-typed-data-layer-runtime.md)).

## 5. `fetch` in handlers and async effects (TSX, issue #1525)

[ADR-075](../../decisions/ADR-075-fetch-shim-and-query-layer.md) section 2 fixes the shape; this is the
accepted form. It is a chain statement of an event handler or of a `useAsyncEffect` body, or an
awaited step of an `async` one (`const items = await fetch(url).then(r => r.json<Item[]>());`, which
takes the body read and no further link), with the
lifetime, error route and bounds of [ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md):

```tsx
fetch(`https://api.example.com/folders/${folder}/items`)
  .then(r => r.json<Item[]>())
  .then(items => setItems(items))
  .catch(e => setError(e.message));
```

| Part | Rule (otherwise `TESSERA_JSX_FETCH_FORM`) |
|---|---|
| URL | A string literal, or a template that substitutes props only. It starts with an entry of `net.baseUrls` in `tessera.json` (`https://host[/path]`; `http` needs `net.allowCleartext`) at a `/` or `?` boundary; a template goes past the base before its first substitution. Each substitution is percent-encoded into one part, and `.` or `..` fails the run |
| Options | A literal object with `method` (literal `GET`, `HEAD`, `POST`, `PUT`, `PATCH`, `DELETE`), `headers` (an object of strings) and `body` (a string; not for `GET`/`HEAD`). No `signal`: the run's cancellation covers it |
| First `.then` | `r => r.json<T>()` or `r => r.text()`. `T` is written: scalars, declared records, lists and `T \| null` |
| Later links | The chain rules of [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 12.3; a `.catch` is required |

Run time (`tessera/appfw/fetch_host.hpp`): the component requires `FetchHost` (`tessera.fetch`), which
the app provides over its `HttpService`; link `tessera_appfw_net`. The request is submitted, so the
interceptors and 401 refresh of section 4 apply, and it is cancelled with the run. `GET`/`HEAD` chains
are replaced by a new run; other methods ignore a second start while one is in flight. A 4xx/5xx is
not a failure by itself, as in a browser; the `.catch` text is `http <status>: ...` when such a body
does not decode, and `<NetErrorKind>: ...` for a transport failure. Decoding ignores extra members,
accepts a missing member only for `T \| null`, and never truncates into an integer. A string-literal
union is decoded as a string: its values are not checked. Design-time preview has no network, so the
step fails into `.catch`; generated code in the interpreted sandbox may not use `fetch`.

Not accepted yet: `await fetch(url)` without the body read (there is no `Response` value), `r.ok`/`r.status`/`r.headers`, inferring `T` from a setter or an
`as` cast, a record as `body`, a `fetch` as a `queryFn`, and variant types. A `Promise.all`, `race` or
`allSettled` member may be `fetch(url).then(r => r.json<T>())` (or `.text()`), mixed with service calls
(a `race` needs one result type).

## 6. Testing

`appfw_data_layer` (`tests/unit/appfw_data_layer_*.cpp`) runs on `ManualClock`, `FakeNet` behind a real
`NetClient`, a hand-driven `TimerQueue` and `CompletionQueue`: typed list and nullable data, failure
mapping and kept data, stale time, dedupe, polling and non-overlap, enabled, scope, push supersession,
removal; mutation success/error/double submit/reset/destruction/invalidation; interceptor order,
single-flight 401 refresh, retry-once, failed refresh, cancel while waiting; `FetchHost` and the
decoding rules. `codegen_fetch_tsx_runtime` runs the generated form under `TestApp`.

## 7. Open

`QueryClient` as the provider behind `useQuery` (invalidation by `queryKey`, `refetch`, `staleTime`, `enabled`), the rest of `fetch` (section 5), the OpenAPI manifest generator, optimistic updates,
retry/backoff, reconnect/focus revalidation, pagination keys, a `send()` refresh path.
