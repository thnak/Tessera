# OpenAPI to typed services: design rationale

Status: **draft** (2026-12-10). Rationale for [ADR-129](../../decisions/ADR-129-openapi-services.md)
and the normative spec [`openapi-services-v1.md`](../specs/openapi-services-v1.md). The spec owns
the mapping table; this note explains why the shape was chosen and what it costs.

Terms: a **generated service** is the C++ concrete class, record structs and decoder/encoder the
build-time generator emits from one local OpenAPI spec. The **manifest** is `ui/services.json`
([`services-manifest-v1.md`](../specs/services-manifest-v1.md)). The **seam** is
`tessera::appfw::HttpService`.

## 1. Context

[ADR-108](../../decisions/ADR-108-typed-data-layer-runtime.md) shipped the runtime half of the typed
data layer: `QueryClient`, `Mutation` and `InterceptedHttpService` over the one `HttpService`, with
typed decoders, errors as values and keyed invalidation. Its "Remaining slices" list names the
OpenAPI-to-services-manifest generator as item 2 (line 81). [ADR-075](../../decisions/ADR-075-fetch-shim-and-query-layer.md)
fixed the surrounding shape: one service interface, a compiler-generated decoder per record type
(section 2), and a query layer that is V1 (section 3). [`query-v1.md`](../specs/query-v1.md)
section 7 lists "the OpenAPI manifest generator" as still open.

Meanwhile the seam is small and stable. `HttpService` has exactly `send`, `submit` and `cancel`
(`include/tessera/appfw/http_service.hpp:48-57`); `NetRequest`/`NetResponse`/`NetError` carry no
platform type; the transport is replaceable by `FakeNet` for tests and by a mock in Studio. A real
admin app still has to write, by hand, one C++ method per endpoint, one struct per response shape and
one JSON decoder per struct. That is the cost this design removes, without moving HTTP into TSX (no
JS runtime, [ADR-024](../../decisions/ADR-024-native-first-boundaries.md)) and without a second
cache.

## 2. The decision at a glance

An OpenAPI document is a build input. At build time the generator:

1. reads and hashes the local spec, resolves local `$ref`s, and validates the supported subset;
2. emits C++ service classes, record structs and JSON decoders/encoders;
3. emits `ui/services.json` entries (`id`, `name`, `cpp.type/header`, `methods[]`) and lets the
   existing `write_services_typings` produce `services.d.ts`.

At run time there is no spec, no parser and no network at build time. TSX reaches the generated
service exactly as it reaches a hand-written one: `useService<T>()`, then `useResource`/`useQuery`
for reads and `useMutation` for writes. The compiler and codegen never learn that a service was
generated.

The normative detail — the mapping table, the diagnostics, the async/idempotent rules, the base-URL
proposal — is in [`openapi-services-v1.md`](../specs/openapi-services-v1.md). This note does not
repeat it.

## 3. Alternatives considered

| Alternative | Why it was not chosen |
|---|---|
| **(a) Generate C++ services at build time (chosen)** | Keeps the existing one-seam boundary, reuses the manifest and the data layer, and stays typed on both sides. The spec becomes a build input like an icon set, with no runtime parser. |
| **(b) A runtime HTTP/JSON layer in TSX** | Impossible: production has no JS runtime and no function values from TSX ([ADR-024](../../decisions/ADR-024-native-first-boundaries.md)); a TSX component cannot own a socket, a promise or a dynamic map. |
| **(c) Hand-written services only (status quo)** | Works, and remains the escape hatch, but the cost is one method, struct and decoder per endpoint; a 100-operation API is thousands of lines of mechanical, error-prone code that drifts from the spec. |
| **(d) Generate TSX-side wrappers** | TSX cannot perform HTTP; a wrapper still has to lower to a C++ service. Generating the wrapper and the service is strictly more surface than generating the service and using `useService<T>()`. |

The choice between (a) and (c) is not exclusive. A project may hand-write a service for one tricky
endpoint and generate the rest; both appear in the same manifest and are indistinguishable to the
compiler.

## 4. Why the manifest is the seam

The generated service is not a new compiler feature. It is a manifest entry plus a header. Three
existing pieces then do the rest:

- the analyzer resolves `useService<Name>()` against `services[].name`
  ([`services-manifest-v1.md`](../specs/services-manifest-v1.md) section 3);
- codegen emits the typed accessor and the `static_assert` that the C++ `kServiceId` matches the
  manifest id (`src/compiler/codegen/src/hooks/emit_services.cpp:245-254`);
- startup validation unions `required_services()` and checks them once
  (`service_requirements.hpp`).

That is why the generator's primary output is the manifest fragment, not a bespoke registration
mechanism. It also means the generated surface can be tested with the same analyzer, codegen and
mock-service tests as a hand-written service, and a Studio mock can substitute the `HttpService` the
generated class calls (ADR-075/ADR-108).

## 5. Determinism, offline input and pinning

The icon importer is the model ([`component-library.md`](component-library.md) section 3.1;
`tools/icons/src/main.cpp:3-40`): a pinned local directory is the only input, nothing touches the
network, two runs produce identical bytes, and `--check` verifies instead of writing. The OpenAPI
generator copies all four properties:

- **Pinned input**: one local file, recorded by path and SHA-256 in the generated header.
- **Offline**: no fetch of the spec, no external `$ref`, no schema registry.
- **Deterministic output**: fixed ordering, no timestamps, no absolute paths, names derived only
  from spec text.
- **`--check` for CI**: a stale generated header or manifest fragment fails the run.

This is what makes a generated service reviewable and cacheable: the diff is the spec change, and
the output is a pure function of the pinned bytes. It also keeps the build usable on a machine with
no network, which the compiler itself requires.

## 6. The one-way boundary

The generated code depends on the runtime; the runtime never depends on the generated code. A
generated method:

```
NetRequest build_request(params, base_url)
    -> HttpService::send/submit(request, token)
    -> decode_<Record>(NetResponse)
    -> std::expected<T, DataError>
```

`QueryClient`/`Mutation` wrap that result; the TSX surface reads it through `useResource`/`useQuery`
or writes it through `useMutation`. Nothing runs the dependency arrow backwards, so the generated
surface can be deleted and regenerated without touching the data layer, and the data layer can
change its transport without knowing a spec exists.

The boundary also fixes failure behavior. A `4xx`/`5xx` is `http_<status>`; a decoder rejection is a
named code; a transport failure is the `NetErrorKind` name; the previous value is kept. Those are
ADR-108 rules, not generator rules, so a hand-written service and a generated one fail identically.

## 7. Costs and risks

- **Generated surface drift.** A spec change regenerates the surface; a TSX call that used a removed
  method or field stops compiling, which is the intended behavior (better than a runtime `undefined`).
  The risk is a project that edits generated files by hand; the headers say "generated, do not edit"
  and `--check` catches a drift from the pinned spec. Cost: one regeneration step in the build.
- **Schema subset.** OpenAPI is larger than IR v1. Recursion, polymorphic schemas, maps and `int64`
  are rejected with a named diagnostic rather than approximated. A project that needs them must use
  a hand-written `bind::` method; the generator stays total over its subset. This is a real limit,
  not a temporary bug: IR records are non-recursive by construction ([`ir-v1.md`](../specs/ir-v1.md)
  section 2.2), and adding variants or maps is a separate IR decision.
- **Name mapping.** `operationId` and schema names are converted to C++/TSX identifiers. A spec with
  two names that collide after conversion is rejected (`TESSERA_OPENAPI_NAME`), never merged. The
  conversion is deterministic and documented, so a rename is visible in the diff.
- **YAML dependency.** YAML needs a parser the project does not have today. It is build-time only,
  permissively licensed, statically linked into the tool, and recorded in `dependencies.md` and
  `THIRD_PARTY_NOTICES.md`. JSON-only projects pay nothing at run time.
- **Security is wiring, not flow.** V1 generates the interceptor declarations for bearer and header
  API keys and leaves token acquisition (OAuth2, OIDC) to the app. A project expecting a generated
  login flow will not find one; the ADR bounds this explicitly.
- **Base URL.** There is no `tessera.json` networking field today, and `net.allowCleartext` is named
  by [`networking-v1.md`](../specs/networking-v1.md) section 3 item 8 without a schema entry. The
  spec proposes an `openapi`/`net` block and uses CLI flags until it lands. This is a coordination
  cost with the project-config owner, not a hidden default.

## 8. Why not parse the spec at run time

A runtime parser would put YAML/JSON and `$ref` handling into the shipped app, add a dynamic type
system TSX cannot use, and make the network-facing surface opaque to the compiler. It would also
break the no-hidden-allocation and no-runtime-parsing rules the build pipeline already keeps. The
build-time route turns the spec into ordinary C++ that the existing analyzer, codegen and tests
already understand.

## 9. Limits (V1)

Streaming/SSE, multipart and urlencoded bodies, file transfer, callbacks, links, webhooks, runtime
server selection, external `$ref`, polymorphic schemas, maps, `int64`, OAuth2/OIDC flows and
cookie parameters are non-goals. Each is a diagnostic naming the spec path, never a silent
approximation. See [`openapi-services-v1.md`](../specs/openapi-services-v1.md) sections 1, 5, 7 and 9.

## 10. Open questions

1. Per-tag versus per-document services for very large specs (V1: per-tag, with an additive
   `x-tessera-service` grouping if needed).
2. Whether structural deduplication of hoisted inline objects is worth a less stable diff.
3. Whether `int64` and maps should be added to IR rather than kept as `bind::` escape hatches.
