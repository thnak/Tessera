# Network middleware v1

Status: accepted with [ADR-158](../../decisions/ADR-158-network-middleware.md) (owner, 2026-12-28); **nothing here
is implemented**. It generalizes the interceptors of [`query-v1.md`](query-v1.md) section 4 over the
`HttpService` of [`networking-v1.md`](networking-v1.md). It is configured in C++ at startup and adds no TSX.

## 1. What exists

`InterceptedHttpService` runs request interceptors before every attempt, and on a 401 refreshes once for all
waiting requests and resends each once. It cannot see responses or wrap a call, and only `submit()`
refreshes: `send()` applies the interceptors alone.

## 2. Shape

```cpp
using NetDone = std::function<void(NetResult)>;
using NetNext = std::function<void(NetRequest, NetDone)>; // the rest of the chain

class NetMiddleware {
public:
    virtual void handle(NetRequest request, const NetContext& context, NetNext next, NetDone done) = 0;
};

// An HttpService: the steps, outermost first, then the transport.
MiddlewareHttpService http(transport, completions, {&log, &retry, &auth});
```

`NetContext` carries the cancellation token and the attempt number.

| Id | Rule |
|---|---|
| MW1 | `send()` and `submit()` MUST run the same chain. |
| MW2 | Requests pass the steps outermost first; responses return in reverse order. |
| MW3 | A step calls `done` exactly once, on the UI thread, and never blocks. The caller's callback is never run inside `submit()`. |
| MW4 | A step MAY answer without calling `next`, or call `next` again after the previous call finished. |
| MW5 | A cancelled request resolves as `cancelled`; no further step or attempt starts. |
| MW6 | The chain is fixed once built. It holds at most 16 steps. |
| MW7 | A request MAY name steps to skip (for example no auth on a sign-in call). An unknown name is an error. |
| MW8 | Redirects, size caps and dropping `Authorization` across origins stay in the transport, so no step can turn them off. |

## 3. Built-in steps

Recommended order: `log`, `retry`, `auth`, transport. A retry then reads the current token.

| Step | Behavior |
|---|---|
| `log` | Method, path, status and duration, redacted as networking-v1 requires (no query string, no `Authorization`) |
| `retry` | Idempotent methods only, a bounded count with backoff on the `TimerQueue`, for timeout, connection failures, 502, 503 and 504 |
| `auth` | Adds the token **only for origins the app lists**; on 401 refreshes once for all waiters and resends each once |
| `headers` | Runs an existing request interceptor function |

The refresh request MUST go to the transport, not through the chain, so it cannot wait on itself.
`InterceptedHttpService` stays as a preset of `headers` and `auth`, with one change in behavior: `send()`
now refreshes too.

## 4. Not covered

Sign-in, sign-out and token storage ([ADR-078](../../decisions/ADR-078-secret-storage-platform-keystore.md) gives the
store); response caching, which the query layer owns; WebSocket and live connections. Turning a response
into `invalid` or `conflict` ([`result-v1.md`](result-v1.md)) happens above the chain.

## 5. Slices

1. The chain, with MW1 to MW8 tested on `FakeNet` and `ManualClock`.
2. `headers` and `auth`; `InterceptedHttpService` over them.
3. `log` and `retry`.

## 6. Decisions

Decided by the owner, 2026-12-28: `retry` is off unless the app adds it; sign-in, sign-out and token storage
are designed next, in [`auth-session-v1.md`](auth-session-v1.md).
