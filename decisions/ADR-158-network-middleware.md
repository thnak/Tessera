# ADR-158: A middleware chain around `HttpService`, shared by `send` and `submit`

- Status: Accepted
- Date: 2026-12-28
- Area: app-framework
- Issues: none
- Evidence: owner decision, 2026-12-28 (`retry` off by default). [http_interceptors.cpp](../src/appfw/http_interceptors.cpp) applies only request interceptors in `send`; the 401 refresh is on the `submit` path.
- Related: [ADR-052](ADR-052-networking-platform-stacks.md), [ADR-075](ADR-075-fetch-shim-and-query-layer.md), [ADR-108](ADR-108-typed-data-layer-runtime.md); spec [net-middleware-v1](../docs/specs/net-middleware-v1.md).

## Context

The owner asked whether auth and networking have a middleware chain. They have request interceptors and a
401 refresh, but no step that wraps a call.

## Decision

1. A step is `handle(request, context, next, done)`; the chain is an `HttpService`.
2. `send` and `submit` run the same chain.
3. `log`, `retry`, `auth` and `headers` are built in; `retry` is off unless the app adds it; `auth` sends a token only to listed origins.
4. `InterceptedHttpService` becomes a preset of the chain.

## Consequences

- An app can add logging, timing or retry without writing a whole `HttpService`.
- `send` starts refreshing on a 401, which is a change in behavior.
- Each request costs one closure per step.

## Alternatives

- Stack `HttpService` wrappers by hand. Possible today, but every wrapper repeats `send`, `submit`,
  `cancel` and the threading rules.
- Add response interceptors to `InterceptorConfig`. Rejected: it still cannot retry or answer without the
  network.
