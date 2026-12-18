# ADR-112: `LiveService`: a live connection with topic observables, reconnect, polling fallback and query invalidation; an opt-in cookie jar

- Status: Accepted
- Date: 2026-12-08
- Area: app-framework
- Issues: #1535
- Evidence: Accepted with owner decisions recorded; [live_service.cpp](../src/appfw/live_service.cpp), [live_codec.cpp](../src/appfw/live_codec.cpp) and [appfw_live_service_tests.cpp](../tests/unit/appfw_live_service_tests.cpp) implement the core; WebSocket/TLS back ends remain unbuilt.
- Related: [ADR-052](ADR-052-networking-platform-stacks.md) (WebSocket was "a separate interface later";
  no implicit cookie jar), [ADR-108](ADR-108-typed-data-layer-runtime.md) (`QueryClient`),
  [ADR-104](ADR-104-timers-and-async-in-effects.md) (timers on the `TimerQueue`),
  [ADR-050](ADR-050/README.md) (`Observable`, services), [networking-v1](../docs/specs/networking-v1.md),
  [live-v1](../docs/specs/live-v1.md) (the normative API of this ADR)
- Terms: a **topic** is a named server-to-client message stream; a **dialect** is the wire format over
  one text-framed connection; a **resync** is the invalidation of every mapped query after a reconnect.
- History: Proposed (2026-12-08). Issue #1535.

## Context

A real admin app (the #1535 port) keeps lists current through a SignalR hub. ADR-052 deferred
WebSocket; ADR-108 shipped the read layer that must refresh when the server says something changed.
What is missing is the connection: status the UI can show, topics a component can read as an
`Observable`, recovery when the link drops, and the join from "a message arrived" to "this query
refetches". The same issue asks for a cookie jar for backends that authenticate by session cookie,
which ADR-052 made opt-in rather than implicit.

## Decision

1. **A transport seam, no socket in the module.** `LiveTransport` (`live_transport.hpp`) is one
   text-framed connection: `connect` never blocks, events arrive on the completion-queue thread, no
   callback after `close()`. A WebSocket back end plugs in later (WinHTTP WebSocket, libcurl ws,
   browser `WebSocket` in Wasm), each needing the dependency rows ADR-052 requires. `FakeLiveTransport`
   ships in the module so every behavior is tested with no network, clock or thread.
2. **Dialects behind `LiveCodec`.** Two ship: plain WebSocket JSON envelopes
   (`{"topic","data"}`) and the SignalR JSON hub protocol v1 (0x1E record separator, handshake, type 1
   invocation as topic message, ping, close). A topic payload is JSON text; the typed decoder is the
   consumer's (a generated one for a record type), as in ADR-108. SignalR's MessagePack protocol and
   WebSocket transport negotiation (`/negotiate`, long-polling and SSE transports) are not built.
3. **Topics and status are `Observable`s** (ADR-050 section 6). `subscribe(topic)` is reference
   counted and returns the topic's `Observable<LiveMessage>`; the status is an `Observable<LiveStatus>`
   (`Idle, Connecting, Connected, Reconnecting, Polling, Closed`). Observables coalesce per flush, so
   the topic observable is "latest message plus a count"; work that must see every message
   (invalidation) runs in the service, not in the observer.
4. **Reconnect is a timer, not a sleep.** Capped exponential backoff on the injected `TimerQueue` and
   `Clock`; optional jitter only through an injected source, so the default schedule is
   deterministic. A connection that reached usable resets the schedule; a failed attempt grows it.
   A connected static session holds no timer (the watchdog is opt-in).
5. **Polling fallback.** After `polling_after_failures` consecutive failures (default 3, 0 = off) the
   status is `Polling`: every mapped query is invalidated at once, then every `poll_interval_seconds`,
   and `on_poll` runs, while reconnect attempts continue. The first usable connection ends polling.
   Polling reuses the HTTP read path, so no second protocol is needed.
6. **Invalidation joins messages to queries.** `invalidate_on(topic, QueryMatcher)` calls
   `QueryClient::invalidate` for every message of that topic (uncoalesced), and for every mapped
   matcher after a reconnect (resync), because messages may have been missed. A matcher without type
   and scope is an error value (ADR-075 section 3). Observed queries refetch now, unobserved ones on
   next activation (ADR-108 section 5).
7. **Silence watchdog.** `server_timeout_seconds` drops a connection that sends no frame for that long
   (one timer re-armed lazily, not per frame), which is what detects a half-open socket.
8. **Opt-in cookie jar.** `CookieJar` plus `CookieHttpService` (a decorator over any `HttpService`)
   add a `Cookie` header and store the final response's `Set-Cookie`. In memory only; RFC 6265
   matching for Domain, Path, Max-Age, Secure and the `__Secure-`/`__Host-` prefixes; bounded count
   and size; no public-suffix list; `Expires` and `SameSite` ignored (documented in
   [live-v1](../docs/specs/live-v1.md)). Without the wrapper nothing changes, so ADR-052's "no implicit
   jar" holds. `NetClient` already drops `Cookie` on a cross-origin redirect.

## Consequences

- The TSX lowering target for a future `useLive(topic)` / `useQuery(..., { invalidateOn })` is one
  tested C++ API; the analyzer slice is not in this change.
- Cost: one `Topic` (an observable plus a few vectors) per topic, one transport, at most three
  timers; nothing runs per frame. A frame is decoded once (a JSON parse per message).
- Limit: a coalesced topic observable can skip intermediate messages between flushes by design.

## Remaining slices (not in this ADR's first commit)

1. A real WebSocket `LiveTransport` per platform (a vendored library, browser `WebSocket`), the loopback
   contract lane, and the dependency rows. **Partly done:** the protocol half is in-tree and tested
   without a socket ([live-v1](../docs/specs/live-v1.md) section 9: URL, opening handshake, RFC 6455
   frames, a strict incremental decoder); the socket, the vendored back end and `wss` TLS (owner
   decisions 1 and 3) are not built.
2. SignalR `/negotiate` (**done** as pure functions, [live-v1](../docs/specs/live-v1.md) section 10; the
   HTTP round trip is the app's `NetClient`), client-to-server invocations with completion results,
   stream items, MessagePack protocol, access-token callback on reconnect.
3. TSX surface: `useLive`, the manifest declaration of an endpoint, `invalidateOn` on `useQuery`,
   Studio mock.
4. Offline signal integration (reconnect on network return instead of backoff only).
5. Cookie persistence through the secret store, and `Expires` parsing, if an app needs them.

## Owner decisions

1. **WebSocket back end: vendor one library, statically linked.** A small MIT or BSD library, so native
   behaves and tests the same on Windows, Linux and macOS (no OS stack differences, and older distro
   libcurl has no WebSocket). The Wasm build uses the browser `WebSocket` behind the same `LiveTransport`
   seam, so the choice stays swappable. Adding it needs the rows in `docs/specs/dependencies.md` and
   `THIRD_PARTY_NOTICES.md`, and no LGPL/GPL.
2. **Polling does not wait for a first success.** Failures count from the first attempt, so a server that
   never accepts a connection (for example a proxy that blocks WebSocket) still falls back to polling after
   `polling_after_failures` consecutive failures and its users do not see a stale screen. A client that was
   connected and then dropped follows the same rule. The `Polling` status has a reason
   (`NeverConnected` or `Dropped`, `LiveService::polling_reason()`, the hub's `polling_reason` cell) so a UI can tell them apart.
3. **TLS back end: mbedTLS** (Apache-2.0, statically linked) for `wss://` and `https://`, chosen over OpenSSL 3 (heavier to vendor
   and build statically) and per-OS stacks (a different TLS stack per platform). It needs its own ADR and the
   `dependencies.md` and `THIRD_PARTY_NOTICES.md` rows; until then `wss://` stays refused.
