# OpenAPI services v1 (build-time generated typed services)

Status: **draft / proposed** (2026-12-10). This is the normative artifact and mapping for the
build-time OpenAPI generator scheduled by [ADR-108](../../decisions/ADR-108-typed-data-layer-runtime.md)
"Remaining slices" item 2 and decided in [ADR-129](../../decisions/ADR-129-openapi-services.md).
Rationale, alternatives and risks: [`openapi-services`](../design/openapi-services.md). This file is
the one normative source for the mapping; the design note and the ADR link to it.

Terms: a **spec** is one local OpenAPI document (JSON or YAML). A **generated service** is the C++
concrete class, its record structs and its decoder/encoder that the generator emits from the spec.
The **manifest** is `ui/services.json` ([`services-manifest-v1.md`](services-manifest-v1.md)). An
**IR type** is a type of [`ir-v1.md`](ir-v1.md) section 2. The **seam** is the existing
`tessera::appfw::HttpService` ([`networking-v1.md`](networking-v1.md) section 2;
`include/tessera/appfw/http_service.hpp`).

## 1. Scope and non-goals

In scope: OpenAPI 3.0.x and 3.1.x, local JSON or YAML; the operations, parameters, request bodies,
responses and `components.schemas` needed for a typed JSON API; generation of C++ services, record
structs, decoders/encoders and manifest entries, all at build time, offline, deterministically.

Non-goals in V1 (each is a diagnostic, never silent degradation): streaming/SSE, multipart and
`application/x-www-form-urlencoded` request bodies, file upload/download, callbacks, links, webhooks,
server variables at run time, runtime spec parsing, and any external `$ref`.

The generated service is a regular service: it is named in TSX only through
`useService<T>()` ([ADR-050](../../decisions/ADR-050/README.md)), read through
`useResource`/`useQuery`, written through `useMutation`
([ADR-115](../../decisions/ADR-115-use-mutation.md), [`query-v1.md`](query-v1.md)), and served over
the one `HttpService` (ADR-075 section 1). No second HTTP path and no second cache is introduced.

## 2. Input

| Rule | V1 behavior |
|---|---|
| Versions | `openapi: 3.0.x` and `3.1.x`. The `info.version` string is not a generator input. A document with another `openapi` major is `TESSERA_OPENAPI_VERSION` |
| Formats | A `.json` file, or a `.yaml`/`.yml` file. Content is sniffed from the bytes, not only the extension; a file that is neither is `TESSERA_OPENAPI_PARSE` |
| Locality | One local file. `$ref` resolves only into the same document (`#/...`). A file, URL or any other external reference is `TESSERA_OPENAPI_REF`; the generator never opens a second file |
| Pinning | The command records the spec path and its SHA-256 in the generated header. A later `--check` run whose spec hash differs is `TESSERA_OPENAPI_HASH`, so a spec change cannot pass unnoticed |
| `$ref` cycles | A cycle through `$ref` that is not a schema cycle is `TESSERA_OPENAPI_REF`; a schema cycle is `TESSERA_OPENAPI_RECURSION` (section 5) |
| Offline | No network access of any kind. This is the same rule as the icon importer ([`component-library.md`](../design/component-library.md) section 3.1) |

YAML needs a parser. It is a **build-time-only** dependency: permissive license (MIT, Apache-2.0,
BSD), statically linked into the generator tool only, never linked into an app or the Wasm designer,
and named in [`dependencies.md`](dependencies.md) and `THIRD_PARTY_NOTICES.md` before it lands. JSON
uses the project's existing strict reader. The generated decoder at run time uses
`tessera::harness::parse_json` (strict RFC 8259, depth-bounded by `kMaxJsonDepth`), which `appfw`
already links (`src/appfw/signalr_negotiate.cpp:65`).

## 3. Pipeline and artifacts

```
tessera openapi generate --spec <file> --out <dir> [--tag <name>]... [--base-url <url>] [--check]
```

The command:

1. reads and hashes the spec, resolves local `$ref`s, and validates the subset below;
2. emits one C++ header per generated service and one shared records header;
3. emits a `ui/services.json` fragment that the project merges into its manifest;
4. runs the existing `services.d.ts` writer (`write_services_typings`,
   `src/compiler/services/src/typings.cpp`) over the merged manifest.

| Artifact | Location | Committed? |
|---|---|---|
| Service and record headers | `<out>/openapi/<Service>.g.hpp`, `<out>/openapi/records.g.hpp` | No (build output) |
| Manifest fragment | `<out>/openapi/services.fragment.json` | No; the project merges it into `ui/services.json` |
| `services.d.ts` | the project's existing generated typings path | No (already generated) |
| Golden fixture output | `tests/golden/openapi/` | Yes, the deterministic reference |

Recommended: generated code lives in the build directory (or `generated/` under `codegen.outDir`,
which the compiler already owns), not in source control; the manifest and the headers are
reproducible from the pinned spec, and `--check` fails a CI run whose checked-in golden or merged
manifest is stale. This mirrors `tessera icons add` (`tools/icons/src/main.cpp:3-40`): pinned local
input, no network, two runs produce identical bytes, and `--check` verifies rather than writes.

Determinism rules: services, methods, parameters, records and members are emitted in a fixed order
(declaration order for members; `tag`, then `operationId`, for methods); no timestamps, absolute
paths, host names or random ids appear in an artifact; the spec path in the header is
project-relative and the hash is content-only; names derive only from spec text (section 4). The
manifest keeps `"version": 1` ([`services-manifest-v1.md`](services-manifest-v1.md) section 2).

The manifest stays the seam. The compiler reads `ui/services.json`, never the generated C++; codegen
reads the IR. A generated service is therefore indistinguishable from a hand-written one to the
analyzer, codegen, startup validation (`required_services`,
`src/compiler/codegen/src/hooks/emit_services.cpp:316-327`) and the mock-service path.

## 4. Service and method mapping

**One service per tag.** Each `tags[]` name becomes one `services[]` entry. An operation with
several tags is emitted into its first tag, and the others are not repeated (one C++ method has one
owning service). An untagged operation goes into a service named from `info.title` (PascalCase), or
`DefaultApi` when the title yields no identifier. This matches the manifest's `name`/`id` pair and
keeps one C++ type per API area instead of one giant type per document.

| OpenAPI | Manifest / generated C++ | Rule |
|---|---|---|
| `tags[0]` | `services[].name` (PascalCase) and `services[].id` (`openapi.<slug>`) | A tag not in `tags[]` is still a service if an operation names it; `id` is the tag lowercased, non-alphanumerics folded to `_`, prefixed `openapi.` |
| `operationId` | `methods[].name` | Verbatim when it is a C++ identifier; otherwise converted deterministically to `snake_case`. Missing `operationId`: derived from `method` + path (`get_pets_by_id`). Two methods of one service that collide after conversion are `TESSERA_OPENAPI_NAME` |
| method order | manifest order | Tags sorted by name; within a tag, operations in path order, then HTTP-method order, then `operationId` |
| path/query parameters | `params[]` in `{ name, type }` order | Path parameters first (path order), then query parameters (declaration order) |
| `header` parameters | `params[]` too | The generated method sets the header on `NetRequest::headers` before sending; the parameter stays typed and visible to TSX |
| `cookie` parameters | none | **Rejected** as `TESSERA_OPENAPI_UNSUPPORTED`: `networking-v1.md` section 1 excludes an implicit cookie jar, so V1 has no place to put a cookie |
| parameter `required` | required vs `optional<T>` | A missing optional parameter is omitted from the request |
| request body, `application/json` | `params[]` entry named `body` | Required body: the record type directly; optional body: `optional<Record>` |
| other request media types | none | `TESSERA_OPENAPI_MEDIA_TYPE` (multipart, urlencoded, text, octet-stream, and a missing content type) |
| `requestBody.required` | `body` required or `optional<...>` | Optional body with no JSON schema is `TESSERA_OPENAPI_MEDIA_TYPE` |
| responses | `methods[].returns` | See section 5 |
| `deprecated: true` | still emitted | Deprecation is documented, not enforced; a TSX call is not an error |
| `x-tessera-async` | `methods[].async` | See section 8 |

## 5. Schema to IR type mapping

`components.schemas` object schemas become declared IR records (`types[]`,
[`ir-v1.md`](ir-v1.md) section 2.2). An inline `type: object` used by exactly one operation is
hoisted into a record named from the operation and parameter (deterministic, `PascalCase`); a second
use of the same inline object is a separate record, never an anonymous type.

IR records are **non-recursive**: a record may not contain itself, directly or through another
record, in any `list<T>` or `optional<T>` wrapper
([`ir-v1.md`](ir-v1.md) section 2.2, "Cycles"). A recursive or mutually recursive schema is
`TESSERA_OPENAPI_RECURSION` naming the field path; it is never flattened or truncated.

| OpenAPI schema | IR type | Notes / diagnostic |
|---|---|---|
| `type: boolean` | `bool` | |
| `type: integer`, no `format` or `int32` | `int` | Generated C++ is `int` (32-bit; `emit_expr_names.cpp:165-166`) |
| `type: integer`, `format: int64` | none | `TESSERA_OPENAPI_TYPE`: IR v1 has no 64-bit integer type and `float` is lossy; use a `bind::` method |
| `type: number`, `float` or `double` | `float` | `double` is accepted but lossy; numbers are `float` at the TSX boundary (ADR-075 section 2) |
| `type: string` | `string` | |
| `type: string`, `format: date-time` | `string` | ISO 8601 text; the generated decoder parses and re-formats with `tessera::time` (`include/tessera/time/iso8601.hpp`), and TSX sees an ISO 8601 string (`chart-time-model.md` section 4). There is no date-time IR type |
| `type: string`, `format: date` | `string` | Same rule, date subset |
| `type: string`, `format: byte`/`binary` | none | `TESSERA_OPENAPI_TYPE`; file/binary is a non-goal |
| `type: string`, `enum` | `string` | IR v1 has no string-literal union type ([`ir-v1.md`](ir-v1.md) section 2 types), so the manifest spells it `string`; the generated decoder enforces the literal set and rejects an unknown literal with `decode_enum` |
| `type: string`, `const` (3.1) | `string` | Treated as a one-value enum |
| `type: array` | `list<T>` | `items` is required; a missing `items` is `TESSERA_OPENAPI_TYPE` |
| `type: object` | a record name | Members follow declaration order |
| `required` members | plain member | |
| non-required members | `optional<T>` | A member that may be absent (and, in 3.1, `null`) is `optional<T>`; "present but null" is the same empty optional |
| `nullable: true` (3.0) / `type: [T, "null"]` (3.1) | `optional<T>` | |
| `additionalProperties` (map) | none | `TESSERA_OPENAPI_TYPE`: IR has no map type; `Record`/`Map` are deferred with `TESSERA_JSX_TYPE_MAP` ([`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md):237). A schema that is *only* a map is rejected; a record with an explicit `properties` map alongside `additionalProperties: false` is fine |
| `oneOf` / `anyOf` / `discriminator` | none | `TESSERA_OPENAPI_POLYMORPHISM`; V1 has no variant type (ADR-075 open question 1) |
| `allOf` | merged record | The narrow V1 subset: one `$ref` to an object plus inline `properties`, or all-object members with disjoint property names. A conflicting member type, a non-object member, or an `allOf` that would need a variant is `TESSERA_OPENAPI_POLYMORPHISM` |
| `not`, conditionals, `patternProperties` | none | `TESSERA_OPENAPI_TYPE` |

Records use the spec's schema names as the IR name, converted to `PascalCase` when needed; two
schemas that map to one name are `TESSERA_OPENAPI_NAME`. A member named like a C++ keyword or an
IR-reserved word is renamed deterministically (`type` -> `type_`, ...) and the rename is recorded in
the generated header.

## 6. Responses, return types and errors

The return type is taken from exactly one success response. The rules:

| Response | `methods[].returns` |
|---|---|
| a `2xx` with a JSON schema | the mapped IR type (a record, `list<T>`, `optional<T>` or a scalar) |
| `204`, or a `2xx` with no content | `void` |
| several `2xx` with the same schema | that type; the responses are otherwise ignored |
| several `2xx` with different schemas | `TESSERA_OPENAPI_UNSUPPORTED` (the generated method has one return type) |
| no `2xx` at all | `TESSERA_OPENAPI_UNSUPPORTED` (a service method must be able to succeed) |
| `4xx` / `5xx` | not part of `returns`; mapped to an error value at run time (below) |
| a `2xx` whose media type is not `application/json` | `TESSERA_OPENAPI_MEDIA_TYPE` |

**Errors are values** (ADR-108 decision 3; [`query-v1.md`](query-v1.md) section 2). The generated
decoder returns `std::expected<T, runtime::DataError>` (`QuerySpec::decode`,
`include/tessera/appfw/query_client.hpp:44-51`) and the data layer publishes the outcome:
a `4xx`/`5xx` is `http_<status>`; a decoder rejection is the generated decoder's code
(`decode_<Record>`, `decode_enum`, `decode_required`); a transport failure carries the
`NetErrorKind` name (`offline`, `timeout`, `cancelled`, ...,
`include/tessera/appfw/net_types.hpp:106-119`). The previous query value stays published in every
case; a mutation is `Error` with the same code and invalidates nothing. The service never throws.

## 7. Security, base URL and servers

**Security schemes** map onto the interceptor seam (`include/tessera/appfw/http_interceptors.hpp`,
ADR-108 decision 7):

| Scheme | V1 mapping |
|---|---|
| `http` / `bearer` | A request interceptor sets `Authorization: Bearer <token>` at send time; the token is read from the app's token source, not embedded in generated code |
| `apiKey` / `in` `header` | A request interceptor sets the named header from configuration |
| `apiKey` / `in` `query` or `cookie` | `TESSERA_OPENAPI_SECURITY` (a query credential is not supported; a cookie jar does not exist) |
| `http` / `basic` | `TESSERA_OPENAPI_SECURITY` (a credential must not be baked into a generated header) |
| `oauth2` / `openIdConnect` | Configuration hooks only: the generator emits the scheme name and documents where a token provider plugs in. No authorization-code, client-credentials or device flow is implemented in V1 |
| multiple schemes | AND is applied as several interceptors; OR is `TESSERA_OPENAPI_SECURITY` (the generated method has one credential path) |

The generated service does not create the token; it exposes the interceptor declarations a project
wires into `InterceptorConfig::request`. A `401` refresh is already the wrapper's job (single-flight,
retry once; `http_interceptors.hpp`), so the generator does not duplicate it.

**Base URL.** There is no runtime `servers` selection in V1. The base URL is chosen at build
configuration time. `servers[].variables` are not supported at run time (`TESSERA_OPENAPI_UNSUPPORTED`);
a `servers[0].url` is used only as the default for the config value, never substituted per request.
Path templating is resolved at call time from the typed path parameters, with RFC 3986 percent
encoding of each path segment and query value. `net_url.hpp` deliberately does not normalize
percent encoding (`include/tessera/appfw/net_url.hpp:20-22`), so the generated request builder
owns the encoding rather than relying on the URL parser.

**Project-config field (proposal, not an existing field).** `tessera.json` today has no networking
or OpenAPI section: [`project-config-v1.md`](project-config-v1.md) lists `app`, `window`, `ui`,
`packages`, `codegen`, `assets`, `build`, `dev`, `runtime`, `loading`, `deepLinks`, `navigation`,
`restore`, `i18n`, `updates`, `buffers`, `tunables`, `diagnostics`, `dependencies`, `compiler` and
`permissions`, and `networking-v1.md` section 3 item 8's `net.allowCleartext` has no schema entry
yet either. V1 therefore proposes (does not assume) two additions, to land in their own
project-config slice:

```json
{
  "openapi": {
    "spec": "api/openapi.yaml",
    "outDir": "generated/openapi",
    "baseUrl": "https://api.example.com/v1",
    "services": [{ "tag": "pets", "baseUrl": "https://pets.example.com/v1" }]
  },
  "net": { "allowCleartext": false }
}
```

Until those fields exist, the CLI flags are the source of truth: `--spec`, `--out` and `--base-url`,
and a base URL is passed to the generated service's constructor. No existing field is invented or
borrowed.

## 8. Async and idempotency

The transport never returns a body synchronously. Mapping rule:

- A **data-returning** operation (a `2xx` with a schema) is emitted `async: true`: `returns` is the
  mapped IR type and the C++ method returns `runtime::Task<T>` and takes the run's `TaskContext`
  first ([`services-manifest-v1.md`](services-manifest-v1.md) section 2). TSX may only `await` it
  inside a `useAsyncEffect` (ADR-104/ADR-124), and `useResource`/`useQuery` may bind it as a read.
- A **`void`** operation is sync `void` by default: the method submits the request and returns; the
  caller observes completion through the query/mutation layer. `x-tessera-async: true` makes it
  `async: true` (`runtime::Task<void>`) so a caller can await completion and its error.
- `x-tessera-async: false` on a data-returning operation is `TESSERA_OPENAPI_ASYNC`: it cannot be
  satisfied without blocking the UI thread, which is forbidden.
- `idempotent: true` (`methods[].idempotent`) is set for `GET`/`HEAD` reads only. The flag controls
  replacement cancellation (ADR-124 decision 12): a replaced read is cancelled and the latest wins;
  a write is never cancelled by replacement. `x-tessera-idempotent: true` on a write is
  `TESSERA_OPENAPI_UNSUPPORTED`, because the flag would let a stale write cancel a newer one.

A generated method builds `NetRequest` (method, URL, headers, JSON body via the generated encoder)
and calls `HttpService::send`/`submit` with the caller's cancellation token. The generated decoder
is a free function `std::expected<T, runtime::DataError> decode_<Record>(const NetResponse&)` and
the encoder `std::string encode_<Record>(const Record&)`. Both are total over the schema subset:
an unknown enum literal, a missing required member, or a wrong JSON type rejects with a named code,
never an untyped value (ADR-075 section 2 lenient-decoding rules apply: extra fields are ignored).

## 9. Diagnostics

Every diagnostic carries the project-relative spec path, the JSON/YAML pointer of the offending
value and the line and column. The generator fails the run; it never emits a partial service or
silently drops an operation.

| Code | When |
|---|---|
| `TESSERA_OPENAPI_VERSION` | the `openapi` version is not 3.0.x/3.1.x, or a required top-level field is missing |
| `TESSERA_OPENAPI_PARSE` | the bytes are neither valid JSON nor valid YAML, or a numeric/boolean shape is invalid |
| `TESSERA_OPENAPI_REF` | an external or unresolvable `$ref`, a `$ref` cycle that is not a schema cycle, or a `$ref` target of the wrong kind |
| `TESSERA_OPENAPI_RECURSION` | a schema contains itself directly or through other records (section 5) |
| `TESSERA_OPENAPI_POLYMORPHISM` | `oneOf`/`anyOf`/`discriminator`, or an `allOf` outside the merged-object subset |
| `TESSERA_OPENAPI_TYPE` | an unmappable type or format: `int64`, `byte`/`binary`, a map, `not`, `patternProperties`, a missing `items` |
| `TESSERA_OPENAPI_MEDIA_TYPE` | a request or `2xx` response whose content type is not `application/json`, or a missing content type |
| `TESSERA_OPENAPI_NAME` | a tag, `operationId` or schema name that collides after conversion, or yields no identifier |
| `TESSERA_OPENAPI_SECURITY` | an unsupported scheme or placement, an OR of schemes, or `basic`/query-key credentials |
| `TESSERA_OPENAPI_UNSUPPORTED` | a documented non-goal: callbacks, links, webhooks, server variables at run time, cookie parameters, several differing `2xx`, no `2xx` |
| `TESSERA_OPENAPI_ASYNC` | `x-tessera-async: false` on a data-returning operation, or a conflicting async declaration |
| `TESSERA_OPENAPI_MANIFEST` | a generated service/method collides with an existing `ui/services.json` entry or a built-in service (`builtin_services.hpp`), or the manifest `version` is not `1` |
| `TESSERA_OPENAPI_HASH` | the pinned spec hash differs from the recorded one under `--check` |

`TESSERA_OPENAPI_NAME` and `TESSERA_OPENAPI_MANIFEST` are the two that keep two APIs from silently
overwriting each other; both name the two colliding pointers.

## 10. Testing

- **Generator unit tests** (`tests/unit/openapi_*_tests.cpp`): one fixture per diagnostic, a valid
  minimal spec, and a byte-for-byte golden of the generated headers and manifest fragment
  (`tests/golden/openapi/`). Two runs over one pinned spec are identical; `--check` is clean after a
  generate and fails after a one-byte spec edit.
- **Decoder/encoder goldens**: JSON round trips for every scalar, `optional<T>`, `list<T>`, an enum
  literal set, a `date-time`, and each required-member / wrong-type / unknown-literal rejection.
- **Contract suite**: `FakeNet`/`NetFake` behind a real `NetClient`, `ManualClock`, no network
  ([`networking-v1.md`](networking-v1.md) section 5): a generated method produces the expected
  `NetRequest` (method, URL with encoded path/query, headers, body), maps a `2xx` to the typed value,
  a `4xx` to `http_<status>`, a transport failure to its `NetErrorKind` name, keeps the previous
  value, and cancels through the token.
- **Manifest/typings test**: the fragment parses with `parse_services_manifest`, every generated
  method's `kServiceId` matches its `services[].id`, and `services.d.ts` types an async method as
  `Promise<T>` and a read as the declared type.
- **Startup validation**: a generated service resolved through `useService<T>()` appears in
  `required_services()` and `find_missing_services` reports it when no provider is registered.

## 11. Versioning

The generator's output format and the manifest are versioned together: `ui/services.json` stays
`"version": 1`, and the generated header records the generator version and the spec hash. Adding a
schema construct that maps to an existing IR type is a minor change; adding an IR type, changing a
mapping row, or emitting a new manifest field is a major change to this spec. A spec change is a
regeneration: the old generated code is replaced wholesale (never patched), the golden moves for a
real change, and a project that needs to stay on the old surface pins the old spec file. The
compile-time `static_assert(T::kServiceId == service_id("<id>"))` in the generated base
(`emit_services.cpp:245-254`) makes a manifest/spec mismatch a build error, not a runtime miss.

## 12. Open questions

1. Whether a per-tag service or a single service per document scales better for very large specs;
   V1 chooses per-tag and can add an explicit `x-tessera-service` grouping later, additively.
2. Whether `int64` should map to a future IR 64-bit integer or stay a `bind::` escape hatch.
3. Whether inline-object hoisting should deduplicate structurally identical objects; V1 emits one
   record per use for determinism and a stable diff.
