# ADR-129: OpenAPI to typed services at build time (no runtime spec parsing)

- Status: Proposed
- Date: 2026-12-10
- Area: app-framework
- Issues: none
- Evidence: Proposed; [openapi-services-v1.md](../docs/specs/openapi-services-v1.md) holds the mapping/spec decisions and the generator is not built.
- Related: [ADR-108](ADR-108-typed-data-layer-runtime.md) (typed data runtime this generates
  against), [ADR-075](ADR-075-fetch-shim-and-query-layer.md) (one `HttpService`, generated
  decoders), [ADR-050](ADR-050/README.md) (`useService<T>()`, service provisioning),
  [ADR-052](ADR-052-networking-platform-stacks.md) (WinHTTP/libcurl/browser back ends),
  [ADR-115](ADR-115-use-mutation.md) (`useMutation` over a service method),
  [ADR-124](ADR-124-promise-style-handler-apis.md) (idempotent reads, `useAsyncEffect`),
  [ADR-104](ADR-104-timers-and-async-in-effects.md) (async effects),
  [ADR-024](ADR-024-native-first-boundaries.md) (no JS runtime),
  [`openapi-services-v1`](../docs/specs/openapi-services-v1.md) (the normative mapping),
  [`openapi-services`](../docs/design/openapi-services.md) (rationale and alternatives),
  [`services-manifest-v1`](../docs/specs/services-manifest-v1.md),
  [`networking-v1`](../docs/specs/networking-v1.md), [`query-v1`](../docs/specs/query-v1.md),
  [`async-data-v1`](../docs/specs/async-data-v1.md),
  [`project-config-v1`](../docs/specs/project-config-v1.md)
- Terms: a **spec** is one local OpenAPI 3.x document. A **generated service** is the C++ concrete
  class, record structs and decoder/encoder emitted from it. The **manifest** is `ui/services.json`.
  The **seam** is `tessera::appfw::HttpService`.
- History: Proposed (2026-12-10). Implements item 2 of [ADR-108](ADR-108-typed-data-layer-runtime.md) "Remaining slices" (issue slice 3); the form and the mapping are in [`openapi-services-v1`](../docs/specs/openapi-services-v1.md).

## Context

ADR-075 fixed the server-data shape: one `HttpService` over `NetClient` (section 1), a compiler-
generated decoder per record type (section 2), and a query layer over the existing data store
(section 3). ADR-108 shipped the runtime half — `QueryClient`, `Mutation`,
`InterceptedHttpService` — with typed decoding, errors as values, mandatory scope and single-flight
401 refresh. Its "Remaining slices" item 2 names exactly this generator and never designs it
(ADR-108 line 81); [`query-v1.md`](../docs/specs/query-v1.md) section 7 repeats it as open.

Without a generator, every endpoint is hand-written: one C++ method, one struct per response shape,
one JSON decoder per struct, and one manifest entry, all mechanical and all able to drift from the
API it claims to implement. A React + Vite admin app expects to point at an OpenAPI file and get
typed calls; today there is no path from the file to a service.

The constraints are fixed and not up for renegotiation in this ADR:

- **No JS runtime and no HTTP in TSX** ([ADR-024](ADR-024-native-first-boundaries.md)). TSX reaches
  the network only through a service resolved by `useService<T>()` (ADR-050).
- **One HTTP path, one cache** (ADR-075/ADR-108). A generated service must sit on `HttpService`, not
  a second client or cache.
- **The build is deterministic and offline.** The compiler and the icon importer already require a
  pinned local input and byte-identical output; a generator that fetches a spec or a remote `$ref`
  would break that.
- **The manifest is the seam.** The compiler reads `ui/services.json`, never a C++ header; codegen
  reads the IR. A generated service must be indistinguishable from a hand-written one at that seam.
- **The IR is a subset.** Records are non-recursive ([IR v1 section 2.2](../docs/specs/ir-v1.md));
  there is no map, variant or `int64` type. A generator must reject what it cannot represent rather
  than approximate it.

## Decision

1. **A build-time generator, not a runtime layer.** `tessera openapi generate --spec <file> --out
   <dir>` reads one local OpenAPI 3.0.x/3.1.x document (JSON or YAML), resolves local `$ref`s, and
   emits typed C++ service classes, record structs and JSON decoders/encoders. The shipped app
   contains no spec, no parser and no network access at build time. The spec is pinned by path and
   SHA-256; `--check` fails a stale output.
2. **The generated service is an ordinary service.** It implements `kServiceId` and the manifest's
   `methods[]` contract, is registered in `ui/services.json` and `services.d.ts`, and is reached in
   TSX only through `useService<T>()`, `useResource`/`useQuery` and `useMutation`. Reads are
   idempotent; data-returning operations are async (`runtime::Task<T>`, awaited in
   `useAsyncEffect`, ADR-104/ADR-124); writes are mutations. No new TSX surface is introduced.
3. **It sits on the existing seam.** A generated method builds a `NetRequest`, calls
   `HttpService::send`/`submit` with the caller's cancellation token, and decodes a 2xx through the
   generated decoder into `std::expected<T, runtime::DataError>`. Errors follow ADR-108 unchanged:
   `http_<status>`, the `NetErrorKind` name, a decoder code, previous data kept. Bearer/header-key
   security maps to the `InterceptorConfig` request interceptors, not to a second auth path; OAuth2
   flows are configuration hooks only in V1.
4. **The spec and the design note carry the detail.** The mapping (`operationId` to method, one
   service per tag, parameter/body/response rules, schema-to-IR subset, diagnostics, base-URL
   proposal) is normative in [`openapi-services-v1`](../docs/specs/openapi-services-v1.md). This ADR
   decides direction and bounds; it does not restate the table.
5. **Reject, never degrade.** An unsupported construct (recursion, polymorphism, a map, `int64`,
   unsupported media type, unresolved `$ref`, a name collision) is a stable `TESSERA_OPENAPI_*`
   diagnostic naming the spec path. The generator produces no partial service.
6. **One-way boundary.** Generated code depends on the runtime; the runtime never depends on
   generated code. The generator and its output can be removed and regenerated without changing the
   data layer.

## Consequences

**Positive**

- An OpenAPI file becomes typed services with no hand-written per-endpoint boilerplate, and the
  analyzer/codegen/mock path needs no change: the generated service is a manifest entry plus a
  header.
- The build stays deterministic, offline and reviewable: the diff is the spec change, and `--check`
  catches drift. This mirrors `tessera icons add`.
- Typing is enforced at compile time: a removed method or field is a build error, and the
  `static_assert` binds the manifest id to the C++ `kServiceId`.

**Negative / risks**

- The supported schema subset is smaller than OpenAPI. Recursive, polymorphic, map-shaped and
  `int64` schemas are rejected; a project that needs them falls back to a hand-written `bind::`
  method. That is a real limit, not a temporary gap.
- The generated surface follows the spec, so a spec change is a source-breaking regeneration. This
  is intended (fail at build time, not at run time) but adds a regeneration step and a golden to
  maintain.
- Name conversion can collide; the generator fails with `TESSERA_OPENAPI_NAME` rather than merging,
  and a project may have to rename an `operationId` in its own spec.
- YAML adds a build-time dependency that must be permissively licensed and recorded in
  `dependencies.md` and `THIRD_PARTY_NOTICES.md`.
- The base URL has no home in `tessera.json` today (`project-config-v1` has no networking or
  OpenAPI section, and `net.allowCleartext` is named only by `networking-v1` section 3 item 8). V1
  uses CLI flags and a constructor argument, and the config block is a proposal, not an existing
  field.

## Alternatives considered

- **Runtime HTTP/JSON layer in TSX.** Rejected: no JS runtime and no function values from TSX
  (ADR-024); TSX cannot own a socket or a dynamic map.
- **Hand-written services only (status quo).** Rejected as the only path, kept as the escape hatch:
  the cost is one method, struct and decoder per endpoint, and drift from the spec is silent.
- **Generate TSX-side wrappers only.** Rejected: TSX cannot perform HTTP, so a wrapper still lowers
  to a C++ service; generating both is strictly more surface.
- **A second HTTP client or cache for generated services.** Rejected by ADR-075/ADR-108: one seam,
  one cache, one set of retry/invalidation rules.
- **Parse the spec at run time.** Rejected: adds YAML/`$ref` handling and a dynamic type system to
  the app, breaks no-runtime-parsing and no-hidden-allocation rules, and is opaque to the compiler.

## Evidence required before Accepted

1. A generator unit suite with one fixture per diagnostic and a byte-identical golden under
   `tests/golden/openapi/`, plus a `--check` test that fails after a one-byte spec edit.
2. Decoder/encoder goldens for every scalar, `optional<T>`, `list<T>`, enum literal sets and
   `date-time`, including each rejection code.
3. A `FakeNet`/`NetFake` contract suite proving the generated request shape (method, encoded
   URL path/query, headers, JSON body), `2xx` typing, `http_<status>` and `NetErrorKind` mapping,
   kept previous data, and cancellation.
4. A manifest/typings test: the fragment parses with `parse_services_manifest`, each
   `kServiceId` matches its id, and `services.d.ts` types async methods as `Promise<T>`.
5. A startup-validation test: a generated service resolved by `useService<T>()` appears in
   `required_services()` and is reported by `find_missing_services` when absent.
6. The YAML parser dependency recorded in `dependencies.md` and `THIRD_PARTY_NOTICES.md`, with the
   license gate (permissive only) and no link into the app or the Wasm designer.
7. A decision on the `openapi`/`net` project-config block with the `project-config-v1` owner (or an
   explicit statement that CLI flags remain the only source in V1).

## Open questions

1. Per-tag services versus one service per document for very large specs; V1 chooses per-tag and
   can add an additive `x-tessera-service` grouping.
2. Whether `int64` and map-shaped `additionalProperties` should be added to IR (a separate IR ADR)
   or stay `bind::` escape hatches.
3. Whether structural deduplication of hoisted inline objects is worth a less stable generated diff.
4. Whether the `openapi`/`net` config block lands in `project-config-v1` before this ADR is
   Accepted.
