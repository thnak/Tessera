# live-feed

A small page that reads the live connection and styles itself from state
([ADR-114](../../decisions/ADR-114-live-hub-tsx-surface.md), [live-v1.md](../../docs/specs/live-v1.md) section 8,
[ADR-113](../../decisions/ADR-113-dynamic-style-values-via-custom-properties.md)).

- `LiveFeedPage.tsx` resolves the built-in `LiveHub` with `useService<LiveHub>()`, reads `status`, `connected`,
  `failures`, `error` and the keyed `topic("orders")` / `count("orders")` cells with `useObservable`, and publishes
  from a handler.
- `live-feed.css` consumes two custom properties the page writes: `--fill` (the meter width, a bare number is px)
  and `--tone` (the status colour). Static frames do no style work, a message restyles the meter only.
- No `tessera.json`, like `samples/settings`: it is a page, not an app. The composition root provides
  `LiveServiceHub` over a `LiveService` (and its transport); in a test, `FakeLiveHub` and `TestApp`
  (`tests/unit/codegen_live_tsx_runtime_tests.cpp` runs the same shapes).
