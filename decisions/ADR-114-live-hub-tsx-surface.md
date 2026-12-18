# ADR-114: The TSX surface of the live connection (`LiveHub`), typed topics, and the style-port follow-ups of ADR-113

- Status: Implemented
- Date: 2026-12-09
- Area: app-framework
- Issues: #1534, #1535
- Evidence: [live_hub.cpp](../src/appfw/live_hub.cpp), [live_hub.hpp](../include/tessera/appfw/live_hub.hpp) and [codegen_live_tsx_runtime_tests.cpp](../tests/unit/codegen_live_tsx_runtime_tests.cpp) implement the LiveHub TSX surface.
- Related: [ADR-112](ADR-112-live-service.md) (the engine this exposes), [ADR-113](ADR-113-dynamic-style-values-via-custom-properties.md),
  [ADR-050](ADR-050/README.md) (`useService`, `useObservable`, `Observable`), [ADR-108](ADR-108-typed-data-layer-runtime.md)
  (`QueryClient`), [ADR-064](ADR-064-astryx-style-component-system.md) (theme tokens),
  [live-v1](../docs/specs/live-v1.md) section 8, [services manifest](../docs/specs/services-manifest-v1.md)
- History: **Proposed** (2026-12-09). Issues #1535 (live) and #1534 (style).

## Context

ADR-112 shipped `LiveService` as a tested C++ API and listed the TSX surface (`useLive`, invalidation from a
component) as a remaining slice. ADR-113 shipped the dynamic-style contract and listed three follow-ups and an
owner check of the palette token names. A component can already read any service `Observable` with
`useObservable(svc.member)` and call any service method from a handler; what was missing is a service whose
members are the live connection.

## Decision

1. **`LiveHub` is a built-in service interface, not a new hook.** `useService<LiveHub>()` needs no manifest
   entry (`builtin_services.hpp`, like `RouterService`). Methods `connect`, `disconnect`,
   `publish(topic, payload)`, `invalidate_on(topic, type, scope)`; observables `status` (string), `connected`
   (bool), `failures` (int), `error` (string) and the keyed `topic(key)` (latest payload, JSON text) and
   `count(key)` (messages seen). No IR, analyzer or codegen change: the reconnect state, the message and
   the refusal are cells, and the call is the ordinary service call of ADR-050. The member names are the
   C++ names (snake_case where two words), because that is how the services manifest spells TSX members.
2. **Typed messages are an app-declared typed observable.** `LiveTypedTopic<T>` turns a topic into
   `Observable<std::optional<T>>` through the app's decoder (and an encoder for `publish`); the app's service
   exposes it and `ui/services.json` lists it as `"optional<Order>"`, so TSX reads a record by field. A payload
   the decoder rejects keeps the previous value and is counted. Generating the decoder from a declared record is
   shared with the typed data layer (ADR-108) and stays a follow-up.
3. **Fire-and-forget with an error cell.** A handler cannot catch, so a refused `publish` (`not_connected`,
   `invalid_payload`, `invalid_topic`) or `invalidate_on` (`missing_scope`) is the `error` cell: the code of the
   last refusal, cleared by the next accepted request. There is **no outbox**: a message published while down is
   refused and counted (`LiveStats::publish_refused`); the component shows `status` and disables the control.
   *Choice for the owner:* an outbox would hide data loss and need ordering and expiry rules.
4. **Reconnect state as cells.** `LiveService::failures()` (consecutive failed attempts, 0 while connected) is a
   new `Observable`; the hub mirrors it with the status. Polling shows as `status == "polling"`, so a UI can
   say "showing refreshed data" without a new cell.
5. **Topic cells subscribe on first use and keep the topic until the hub dies.** A keyed observable is created at
   mount (never in a frame) and its address is stable, as `RouterService::param` requires. A cell created after a
   message started from that message.
6. **Test double.** `FakeLiveHub` (`live_hub_fake.hpp`) drives the cells by hand for component tests that
   need no transport. Behavior of the machine itself is tested with `LiveService` and `FakeLiveTransport`; the
   TSX test (`codegen_live_tsx_runtime`) runs the generated components under `TestApp` over a real
   `LiveService` on the app's clock and timers.
7. **`publish` is a codec operation.** `LiveCodec::publish` produces the envelope `{"op":"publish",...}` or a
   SignalR invocation of a configurable target (default `Publish`) and returns an empty frame for a payload that
   is not JSON, so a broken frame never reaches the wire.
8. **Style: the ADR-113 follow-ups.** (a) `tessera sx-classify --project <dir>` walks `.tsx` files and writes
   `*.ported.tsx` and `sx-port.css` next to nothing it owns; it lists elements that already have a
   `className` or `style` for a manual merge. (b) The `TESSERA_JSX_SUBSET_STYLE_DYNAMIC` fix-it names the
   custom-property pattern. (c) The palette token names were checked against ADR-064: paths the bundled themes
   define map to their tokens (`primary.main` is `--accent`, `text.secondary` is `--on-surface-muted`,
   `shape.borderRadius` is `--radius-md`); the rest keep `--color-<group>-<shade>` and are reported as "define in
   the project theme". *Choice for the owner:* no new bundled tokens for `secondary`, `info` and `grey`.

## Consequences

- No new diagnostic, IR field or hook. The TSX surface is three lines of manifest plus one C++ interface.
- Cost per hub: six cells and one observer on the service status and failures; per used key two cells and one
  observer. Nothing runs per frame.
- A component that wants a typed message needs an app-owned service (a few lines) until decoders are generated.

## Alternatives

- **A `useLive(topic)` hook** with a manifest entry and an environment provider like `useResource`: rejected for this
  slice; it would thread a new IR kind through rules, lowering, validation and codegen to return the same four
  cells. It can be sugar over `useService<LiveHub>()` later (the timer sugar pattern) with no change here.
- **An outbox for `publish`:** rejected (item 3).
- **One observable per message of a topic:** the observable coalesces per flush by design (ADR-112 item 3); work that
  must see every message is `invalidate_on`, which runs in the service.

## Follow-up

- Sugar `useLive("orders")` returning `{ status, message, count, publish }` over the hub.
- Generated decoders and encoders for a declared record (with ADR-108).
- ~~The `Polling` status reason (ADR-112 owner decision 2)~~ done: the hub's `polling_reason` string cell
  (`never_connected` or `dropped` while polling, empty otherwise).
- A real WebSocket `LiveTransport`, SignalR negotiation.
- A frame-level test of the layout/paint split for a custom property that feeds `width` versus `color` through
  `FramePipeline` (ADR-113 follow-up; the TestApp test covers the generated update path and bounds).
