# Live connection service v1

Normative API of [ADR-112](../../decisions/ADR-112-live-service.md) (issue #1535). Headers are under
`include/tessera/appfw/`; the module is the `tessera_appfw_live` library (the cookie jar is in
`tessera_appfw_net`). Everything runs on the UI thread, never blocks, and reads time only from the
injected `Clock`.

## 1. Transport seam (`live_transport.hpp`)

`LiveTransport::connect(endpoint, sink)` returns false when refused before anything started (the sink
is then never called); otherwise exactly one `on_open` or `on_closed` follows. `send` is false with no
open connection. `close()` ends the connection and no sink call follows it. A frame is one complete
text message. `FakeLiveTransport` (`live_fake.hpp`) drives `open`, `frame`, `drop` and
`refuse_next(n)` from the test.

## 2. Dialects (`live_codec.hpp`)

| | envelope | signalr json (v1) |
|---|---|---|
| handshake | none | `{"protocol":"json","version":1}` + 0x1E, reply `{}` or `{"error":...}` |
| subscribe | `{"op":"subscribe","topic":t}` | invocation `Subscribe` (configurable) with `[t]` |
| message | `{"topic":t,"data":D}` | invocation, `target` = topic, one argument = payload, several = array |
| liveness | `{"op":"ping"}` / pong | type 6 ping answered by type 6 |
| close | `{"op":"close","reason":r}` | type 7 with `error` |

A payload is canonical JSON text. A malformed record is a `Malformed` event (counted, never fatal) and
does not abort the rest of its frame. Types 2-5 of SignalR are ignored.

## 3. `LiveService` (`live_service.hpp`)

- `start()` / `stop()`: idempotent; `stop()` cancels every timer and closes the transport (status
  `Closed`); `start()` again begins fresh with a zero failure count.
- `status()`: `Observable<LiveStatus>` over `Idle, Connecting, Connected, Reconnecting, Polling,
  Closed`. `Connecting` also covers the SignalR handshake: topics are not sent before it completes.
- `subscribe(topic)`: reference counted; the same topic returns the same `Observable<LiveMessage>*`.
  Empty topic: error `invalid_topic`. The first reference sends the subscribe frame (immediately when
  usable, else at the next open); the last `unsubscribe` sends the unsubscribe frame and destroys the
  observable. `LiveMessage{payload, sequence}`: latest payload and a 1-based per-topic count.
- `invalidate_on(topic, matcher)`: see section 5. Error `missing_scope` for a matcher without type or
  scope. The topic stays subscribed while it has a matcher.
- A message for a topic with no reference and no matcher is dropped uncounted.

## 4. Reconnect and polling

After a connection ends or an attempt fails: `failures += 1` (reset to 0 first when the connection had
been usable), status `Reconnecting`, and the next attempt is `min(max, initial * multiplier^(failures-1))`
seconds later (defaults 0.5, 30, 2). `jitter_fraction` with an injected `random01` scales the delay by
`1 - fraction * random01()`; without a source there is no jitter. When `polling_after_failures`
(default 3; 0 disables) is reached the status is `Polling`: all matchers are invalidated at once and
`on_poll` runs, then again every `poll_interval_seconds`; reconnect attempts continue. A connection
that becomes usable cancels polling. `server_timeout_seconds` (default 0 = off) is the silence
watchdog; a drop it causes counts in `watchdog_drops`. A full timer queue is counted in
`timer_refusals`.

## 5. Invalidation to query refresh

For each message of a mapped topic, `QueryClient::invalidate(matcher)` runs for every matcher of the
topic, before any coalescing (`LiveService::stats().invalidations` counts calls). After a reconnect
that follows an earlier usable connection (`resyncs`) every matcher of every topic is invalidated once.
Without `set_query_client` nothing is invalidated.

## 6. Cookie jar (`cookie_jar.hpp`), opt-in

`CookieHttpService(inner, jar)` is an `HttpService` decorator: it adds `Cookie` from the jar unless
the caller set one, and on `submit` stores every `Set-Cookie` of the final response (`send` only adds
the header, like `InterceptedHttpService`). `CookieJar`: in memory; `Domain` must domain-match the
host and contain a dot (or equal the host); `Path` defaults to the request directory; `Secure` is
refused from, and never sent over, cleartext; `__Secure-` needs `Secure`; `__Host-` needs `Secure`,
no `Domain` and path `/`; `Max-Age <= 0` deletes; same name+domain+path replaces; the oldest cookie
is evicted past `max_cookies`. Ignored by design: `Expires` (a cookie without `Max-Age` lives for the
process), `SameSite` (every request is first-party), public suffixes. Cookie values are never logged.

## 7. Publishing and the failure cell

`LiveService::publish(topic, payload)` sends `payload` (JSON text) on `topic`: envelope
`{"op":"publish","topic":t,"data":D}`, SignalR an invocation of `publish_target` (default `Publish`) with
`[t, D]`. Errors are values: `invalid_topic`, `invalid_payload` (not JSON), `not_connected`. There is no outbox;
a refusal counts in `stats().publish_refused` (`published` counts sends). `failures()` is an `Observable<uint32>`: the
consecutive failed attempts since the last usable connection.

## 8. TSX: `LiveHub` (ADR-114)

`tessera::appfw::LiveHub` (`live_hub.hpp`, service id `tessera.live`) is a built-in service interface:
`useService<LiveHub>()` needs no manifest entry. `LiveServiceHub` implements it over a `LiveService` (which must
outlive it); `FakeLiveHub` (`live_hub_fake.hpp`) is the component-test double.

| Member | TSX type | Meaning |
|---|---|---|
| `connect()`, `disconnect()` | call | `LiveService::start/stop` |
| `publish(topic, payload)` | call | payload is JSON text, e.g. a template literal; a refusal is `error` |
| `invalidate_on(topic, type, scope)` | call | every message, resync and poll invalidates the `QueryClient` queries of that type and scope; empty type or scope is `missing_scope` |
| `status` | string observable | `idle`, `connecting`, `connected`, `reconnecting`, `polling`, `closed` |
| `connected` | bool observable | `status == "connected"` |
| `failures` | int observable | consecutive failed attempts, 0 while connected |
| `error` | string observable | code of the last refused request, empty after an accepted one |
| `topic("key")` | keyed string observable | latest payload of the topic (JSON text), empty before the first message |
| `count("key")` | keyed int observable | messages seen on the topic |

```tsx
const live = useService<LiveHub>();
const status = useObservable(live.status);
const latest = useObservable(live.topic("orders"));
<Button onClick={() => live.publish("orders", `{"id":${id}}`)} />
```

A key is a string literal; its observable subscribes the topic on first use and keeps it until the hub is
destroyed. **Typed messages:** `LiveTypedTopic<T>` (`live_typed.hpp`) exposes a topic as
`Observable<std::optional<T>>` through the app's decoder (and encoder for `publish`); the app's service lists it in
`ui/services.json` as `"optional<Order>"` and TSX reads fields (`order?.name`). A payload the decoder rejects keeps the
previous value and counts in `decode_failures()`.

## 9. Tests

`codegen_live_tsx_runtime` compiles two TSX components through the real front end and runs them under `TestApp` over a
real `LiveService` on the app's clock and timer queue and a `FakeLiveTransport`: the status, connected and failure cells
through a drop, backoff reconnect and clear, topic payload and count, a typed topic read by field and published through
its encoder, a refused publish in the `error` cell, and unmount releasing every subscription. `appfw_live` covers the
codec publish frames, `publish`, the hub cells, `FakeLiveHub` and `LiveTypedTopic`.

## 10. Engine tests

`appfw_live` (`tests/unit/appfw_live_*.cpp`): codecs, handshake gating, subscription reference
counting, backoff growth, cap and reset, jitter, polling entry and exit, polling interval, message and
resync invalidation, watchdog, stop/restart, destruction cancelling timers, and the cookie jar and
wrapper. All on `ManualClock`, `FakeNet` and `FakeLiveTransport`.
