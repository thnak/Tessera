# Async status, timing and progress v1

Status: accepted with [ADR-154](../../decisions/ADR-154-async-status-timing-progress-hooks.md) (owner,
2026-12-28); **nothing here is implemented**. "V1" means the first-release scope ([AGENTS.md](../../AGENTS.md#non-negotiables),
item 8). It adds observation APIs over [`async-data-v1.md`](async-data-v1.md),
[`pending-ui-v1.md`](pending-ui-v1.md) and [`query-v1.md`](query-v1.md); it changes no fetch, cache or
epoch rule.

Term: an **operation** is one query or resource fetch, or one mutation call.

## 1. What exists today

| Question a UI asks | Today |
|---|---|
| Is it loading? | `q.status`, `q.isPending` (`loading`), `q.isFetching` (`loading` or `refreshing`), `q.isError` (query-v1 section 4.1); mutations: `isPending`, `isError`, `error` ([ADR-115](../../decisions/ADR-115-use-mutation.md)) |
| Is it taking long? How long? | Nothing. The store keeps `updated_at` (the last write), not a fetch start or duration |
| How far is it? | Nothing. `HttpService` delivers one buffered result and no byte counts; `FetchHandle` only resolves or fails |

The members above stay as they are. The hooks below add to them.

## 2. Three hooks, one question each

Each hook takes an operation handle (a `useQuery`, `useResource` or `useMutation` binding declared above
it) and returns scalar fields, so they bind, pass as props and drive `ProgressBar` with the existing
expression language. A component pays only for the hooks it calls.

```tsx
const orders = useQuery({ queryKey: ["orders", tenant, page], queryFn: () => api.loadOrders(page) });
const load = useLoadState(orders, { delayMs: 150, minVisibleMs: 300 });
const time = useElapsed(orders, { tickMs: 1000, slowAfterMs: 4000 });
const progress = useProgress(orders);
```

### 2.1 `useLoadState(op, options?)`: is it loading?

| Field | Type | True when |
|---|---|---|
| `isLoading` | bool | A fetch is in flight and there is no data (skeleton) |
| `isRefreshing` | bool | A fetch is in flight and data is shown (subtle indicator) |
| `isSubmitting` | bool | The mutation is pending; always false for a read |
| `isBusy` | bool | Any of the three |
| `showBusy` | bool | `isBusy` with anti-flicker: it turns true only after `delayMs` (default 0) and then stays true for at least `minVisibleMs` (default 0) |

`isBusy` is for behavior (disable a button); `showBusy` is for what is drawn.

### 2.2 `useElapsed(op, options?)`: how long?

| Field | Type | Meaning |
|---|---|---|
| `elapsedMs` | int | Time since the operation in flight started; 0 when idle |
| `lastDurationMs` | int | Duration of the last settled operation, success or failure; -1 before the first |
| `isSlow` | bool | The operation in flight has run for `slowAfterMs` or more (default 0: never) |

`elapsedMs` changes every `tickMs` (default 1000, minimum 100) and only while an operation is in flight.

### 2.3 `useProgress(op)`: how far is it?

| Field | Type | Meaning |
|---|---|---|
| `known` | bool | A total is known, so a determinate indicator is honest |
| `percent` | int | 0 to 100; 0 when `known` is false |
| `loaded`, `total` | float | Amounts in `unit` (float, because byte counts pass 2^31); `total` is 0 when unknown |
| `unit` | string | `"none"`, `"bytes"`, `"items"` or `"steps"` |
| `remainingMs` | int | Estimated time left; -1 when there is no honest estimate |

A UI draws `ProgressBar value={progress.percent}` when `known`, and a `Spinner` otherwise.

"How long will it take" is `remainingMs`; "how long has it taken" is `elapsedMs`.

## 3. Rules

| Id | Rule |
|---|---|
| ST1 | `elapsedMs` MUST start when the fetch starts or `mutate` is accepted, read the injected `Clock`, and include interceptor waits and retries. A reader that joins a deduped fetch sees the same start. |
| ST2 | A newer fetch of a key, a push, a key change or `reset()` ends the old operation: its time and progress MUST NOT appear on the new one. |
| ST3 | Progress MUST come from a measurement (bytes moved, items or steps a provider counted). The framework MUST NOT animate or guess a value (async-data-v1 section 6, "no fake progress"). |
| ST4 | Within one attempt `loaded` MUST NOT decrease and MUST NOT exceed a non-zero `total`. A retry starts again from 0. |
| ST5 | `remainingMs` MUST be -1 unless `known` is true, at least two reports and 1 s of the attempt have passed, and `loaded` is above 0. The estimate is `(total - loaded) * elapsed_of_attempt / loaded`. |
| ST6 | A report MAY come from any thread. Reports are coalesced: a reader sees the latest one at a tick boundary, and a report never blocks or runs a callback inline. |
| ST7 | No per-frame work. A timer exists only while a mounted binding needs it (`delayMs`, `minVisibleMs`, `tickMs`, `slowAfterMs`) and an operation or a `minVisibleMs` hold is active. An idle UI presents nothing. |
| ST8 | An operation that nothing observes through these hooks MUST NOT allocate for them, and reading `q.status` alone MUST NOT re-run on a progress report. |
| ST9 | A progress announcement follows [`accessibility-v1.md`](accessibility-v1.md) section 10.1 (at most one per second). |
| ST10 | When the key of a read changes (a new page or filter), the previous data MUST stay published, with status `refreshing`, until the new key has data ([`pending-ui-v1.md`](pending-ui-v1.md) section 3.1). If the new key fails first, the previous data stays beside the error. A change of `scope` (user or tenant) MUST NOT carry data over. |

## 4. Where the numbers come from

| Source | Change needed |
|---|---|
| Start and end times | `DataStore` fetch state and `MutationCell` record them from the clock |
| Provider-counted items or steps | `FetchHandle::report(loaded, total, unit)`; a matching `report` callback on the mutation seam |
| Transfer bytes | An optional `NetRequest` progress callback, set only when something observes; [`networking-v1.md`](networking-v1.md) changes first |

Transfer progress has two honest limits. A compressed response can state a compressed length while the
client counts decompressed bytes: a back end that cannot count before decoding MUST report `total` 0.
The browser `fetch` API gives no upload progress events, so the Wasm preview reports upload as unknown.
The support of each native back end is not yet checked.

The times and progress live beside `PublishedState`, not in it, so a reader that does not use these
hooks copies no extra words.

## 5. Slices

0. Keep previous data across a key change (ST10). From reading the code, `StoreResource::rebind` clears
   its cached state and reads the new key's own entry, so a page change shows `loading` with no data. This
   was not run: the slice starts with a test that shows it.
1. `useLoadState` without `delayMs` and `minVisibleMs`: derived from state that already exists.
2. Operation times, timers, `useElapsed` and the two anti-flicker options.
3. Provider-counted progress and `useProgress`.
4. Transfer bytes per net back end.

Tests use `ManualClock`, `FakeNet` and a hand-driven `TimerQueue`, and cover ST1 to ST8 and ST10. A wrong
form reuses `TESSERA_REACT_HOOK_FORM` and `TESSERA_REACT_HOOK_ARG`.

## 6. Decisions and open questions

Decided by the owner, 2026-12-28:

- One hook per question, not members such as `q.progress.percent`.
- "How long" covers both time spent (`elapsedMs`) and estimated time left (`remainingMs`).
- Previous data stays visible across a page change (ST10): the code changes, not pending-ui-v1.

Open:

1. Should a data age (`dataAgeMs`, "updated 2 min ago") join `useElapsed`?
2. Should one call combine several operations (a page that waits for three queries)?
3. A child component cannot receive a handle (props are scalars), so hooks are called where the query is and fields are passed down. Is that enough for V1?
