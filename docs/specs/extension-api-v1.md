# Extension API v1

Status: draft, version 0.1 (`kExtensionApiVersionMajor` 0, `kExtensionApiVersionMinor` 1).
Normative companion to [ADR-082](../../decisions/ADR-082-add-on-packages-and-extension-api.md) for
tier 1 (build-time add-ons) and tier 2 (the Extension API). Owns the surface, its version and the
conformance bar; the manifest fields and merge rules live in
[add-on-manifest-v1](add-on-manifest-v1.md), and the artifact versions live in
[versioning-v1](versioning-v1.md).

Terms: an **add-on** is a Tessera package listed in `tessera.json` `packages` whose
`tessera-package.json` carries add-on fields (`requires`, `contributes`, `native`, `capabilities`).
A **contribution** is one item an add-on adds (component, stylesheet, element, service, shader,
asset). The **Extension API** is the set of headers, manifests and compiler rules an add-on may
depend on, with its own semantic version. The **link-graph check** is ADR-012's static-link gate
(`scripts/check_static_link.py`), which verifies a binary's dynamic dependencies against the
per-OS allowlist. **V1** does not load add-on code at run time; tier 3 is a spike only, not run for V1
([ADR-082 section 6](../../decisions/ADR-082-add-on-packages-and-extension-api.md#6-runtime-add-ons-a-spike-not-a-decision)).

## 1. Surface

### 1.1 Headers

A public header under `include/tessera/**` is part of the Extension API when its header comment
carries the exact line

```cpp
// tessera: extension
```

The marker is opt-in per header. Headers without it remain public framework headers under
versioning-v1 section 4, but are not promised to add-ons; internal headers (`src/`, `detail/`)
are never part of the API. Removing the marker from a header that carried it, or adding one and
later dropping it, is a breaking Extension API change even if the declaration text is unchanged.

Currently marked:

| Header | Contents |
|---|---|
| [`include/tessera/extension/version.hpp`](../../include/tessera/extension/version.hpp) | Version constants of this API and of the framework (section 2) |

The public-API baseline (`scripts/public-api-baseline.txt`) records every marked header as an
`extension <path>` line, so a marker appearing or disappearing is visible in the baseline diff
(versioning-v1 sections 4 and 11.4). `scripts/check_public_api.py` fails on any unapproved change
to either the `extension` line or the constants below.

### 1.2 Manifest schemas

The manifest schemas an add-on writes are normative and versioned in their own specs:

| Artifact | Spec | Extension API relevance |
|---|---|---|
| `tessera-package.json` (`requires`, `contributes`, `native`, `capabilities`) | [add-on-manifest-v1](add-on-manifest-v1.md) and [package-manifest-v1](package-manifest-v1.md) | The add-on's declaration; unknown fields, keys and kinds are errors |
| `tessera.json` `packages` and `permissions` | [project-config-v1](project-config-v1.md), [permissions-v1](permissions-v1.md) | Enables the add-on and grants capabilities; an add-on is active only when listed |
| `ui/services.json` | [services-manifest-v1](services-manifest-v1.md) | Service interfaces `useService<T>()` may name, now merged from the application and every add-on into one registry |
| `ui/elements.json` | [custom-elements-v1](custom-elements-v1.md) | Element ids, props, events, input, semantics and render fields, merged across packages into `elements.d.ts` and the runtime registry |
| Shader manifest (`contributes.shaders`) | [shader-manifest-v1](shader-manifest-v1.md) | New `shader_id` entries; only Vulkan GLSL is compiled, WGSL is validated and listed |
| Stylesheet contribution (`contributes.stylesheets`) | [stylesheet-v1](stylesheet-v1.md), [compiled-stylesheet-v1](compiled-stylesheet-v1.md) | Application-origin CSS that joins the cascade before the application's own sheet; `@layer tessera-ui` is reserved |
| Asset contribution (`contributes.assets`) | [add-on-manifest-v1](add-on-manifest-v1.md) and [project-config-v1](project-config-v1.md) | Embedded as an add-on asset bundle; names are case-insensitively unique across the application |

Adding an optional manifest field or a contribution kind is not a version change of this spec when
its spec says so; changing the meaning of an existing field, or accepting today's errors
differently, is a breaking Extension API change and moves the major (section 2).

### 1.3 Compiler and build rules

The compiler rules below are part of the surface because a correct add-on depends on their
diagnostics and generated output:

| Rule | Normative source |
|---|---|
| `requires.tessera` and `requires.extensionApi` checked before source parsing | add-on-manifest-v1, `TESSERA_PACKAGE_REQUIRES` |
| Contribution paths, kinds, native sources and asset names validated; reserved `tessera.*` ids and `@layer tessera-ui` rejected | add-on-manifest-v1, `TESSERA_PACKAGE_*` |
| Services and elements from every package merged in `packages` order; id/name collisions are errors naming both providers | add-on-manifest-v1 "Merging services and elements" |
| `services.d.ts` is generated from the merged services; `elements.d.ts` from the merged elements | add-on-manifest-v1, services-manifest-v1, custom-elements-v1 |
| `useService<T>()` resolves only a declared interface in the application component scope; the generated base includes the interface header and static-asserts `T::kServiceId` (diagnostics `TESSERA_CG_SERVICE_NOT_INTERFACE`, `TESSERA_CG_SERVICE_UNDECLARED`, `TESSERA_CG_SERVICE_ID_MISMATCH`) | services-manifest-v1, ADR-050 |
| Custom elements: `ui/elements.json` entries and the native `CustomElement` protocol; element TSX and pipeline resolution are implemented in their own slices | custom-elements-v1 |
| `capabilities` are checked against the permissions vocabulary and the application's `tessera.json` grants (`TESSERA_ADDON_CAPABILITY_UNGRANTED` error, `TESSERA_ADDON_CAPABILITY_UNUSED` warning); this is a review and audit aid, not a sandbox | add-on-manifest-v1 "Capabilities", permissions-v1 |
| Build integration (`cmake/TesseraAddOns.cmake`): `native.sources` compile into the application target, `native.include` joins its include path, shaders compile with `glslc` at build time, assets embed into `<target>_add_on_assets` | add-on-manifest-v1 "Build integration" |

### 1.4 Native code rules

Native add-on code is compiled and statically linked into the application, exactly like framework
code (ADR-012, ADR-024 item 5). No dynamic plugin ABI, `dlopen`, or runtime native loading exists
in V1. An add-on's native source follows the framework code rules: C++23, no RTTI or hidden
allocation on frame paths, exceptions only at boundaries, never block the UI thread, static
permissively licensed third-party libraries, and entries in `THIRD_PARTY_NOTICES` / SBOM. Public
headers an add-on includes are the Extension API plus unmarked public headers as source-compatible
in a minor (section 3).

## 2. Version

The version lives in [`include/tessera/extension/version.hpp`](../../include/tessera/extension/version.hpp):

| Constant | Value at v0.1 | Meaning |
|---|---|---|
| `kExtensionApiVersionMajor` | 0 | Breaking changes; pre-1.0 a minor may break (versioning-v1 section 1) |
| `kExtensionApiVersionMinor` | 1 | Additive compatible changes |
| `kExtensionApiVersion` | `(major << 16) \| minor` | Packed value for diagnostics and comparisons |
| `kFrameworkVersionMajor/Minor/Patch` | 0.1.0 | Framework version checked against `requires.tessera`; reported by the compiler driver and recorded by `tessera new` |

Rules:

- A breaking change to section 1 moves the major; an additive compatible change moves the minor;
  a comment-only change moves neither.
- Moving the `// tessera: extension` marker off a header, or removing a marked declaration, is
  breaking. Adding a new marked header or a compatible declaration is additive.
- `requires.tessera` is checked against the framework version; `requires.extensionApi` against the
  Extension API's major and minor (patch 0). A requirement is either exact `X.Y.Z` or `^X.Y.Z`
  (same grammar as `packages[].version`). Exact requires equality; caret requires the same major
  and an installed version at least `X.Y.Z` (so `^0.1.0` accepts `0.1.0`, later `0.1.x` and later
  `0.x` minor versions, and rejects another major). An unsatisfied range fails with
  `TESSERA_PACKAGE_REQUIRES` naming the package, key, range and actual version, before any source
  is parsed. Unsupported pre-release/build metadata is rejected by the grammar.
- Compatibility is source-level. An add-on is rebuilt against the application; no binary ABI is
  promised. Bumping the Extension API version does not bump `schemaVersion` of a manifest, but a
  change to a manifest's accepted shape follows that spec's own version rules.
- Version changes update `include/tessera/extension/version.hpp`, pass the public-API gate for any
  declaration change (the baseline records declarations and marked headers, not their values), and
  add the migration note (versioning-v1 sections 6, 9).

## 3. Compatibility

Within one major version an add-on written to the documented surface keeps compiling and behaving:

- Marked headers keep their declarations and semantics; new declarations may be added.
- Manifest fields keep their meaning; new optional fields may be added only where the field's spec
  says they are optional and ignored by old readers, never making an old manifest error.
- Diagnostics may be added for previously accepted broken input; an error code is not removed
  without a major bump.
- Compiler-generated names an add-on may reference (the generated base, add-on stylesheet and
  shader table names) are additive; the generated developer class is never rewritten (ADR-040).

Breaking changes follow the deprecation window of versioning-v1 section 6; pre-1.0 the window may
be shorter and the migration note states it. Debug symbols, internal headers, source layout under
`src/`, and generated C++ internals are not part of the surface.

## 4. Conformance set

ADR-082 section 5 defines the conformance bar. A package is **conformant** when all four hold for
each contribution it ships:

1. **Windows and Linux lanes.** It builds in the CI lanes on both platforms: Linux builds all
   targets and runs the full ctest suite; Windows PR builds list the conformance fixture target and
   run it in the PR ctest filter, and a push to `main` builds and runs the whole suite. A fixture
   that is host-only must still compile on both compilers (MSVC `/W4 /WX`, GCC `-Werror`).
2. **Link-graph check.** The conformance executable passes `scripts/check_static_link.py` on both
   platforms (no dynamic C/C++ runtime, no third-party dynamic library outside the per-OS allowlist)
   and links no plugin loader. This is the ADR-012 gate; the add-on is statically linked into the
   application.
3. **Visible evidence.** Each visual contribution ships a golden or automation test. An
   automation test under `tessera_testing` (scene geometry, text, snapshot, a11y tree) is
   sufficient when the contribution is host-only; a rendered contribution adds a deterministic
   golden from lavapipe or the CPU rasterizer (never a real GPU) under `tests/golden/`.
4. **Accessibility notes.** The package documents, for every component it contributes and to the
   ADR-032 item 4 bar: role, name, states and actions; keyboard and focus behaviour; disabled and
   read-only behaviour; touch target; text scale; high contrast; reduced motion; and loading,
   empty and error states. Notes that describe only what the framework provides must say so.

The framework owns the conformance set and the reference fixture, not third-party packages: there
is no registry, list or endorsement. A package that passes may say so in its manifest or
documentation; V1 defines no mandatory manifest field for it and the framework keeps no list. The
conformance rules are a quality bar, not a capability or security boundary (capabilities remain a
review aid, section 1.3).

### 4.1 Reference fixture

[`tests/fixtures/add_ons/conformance/`](../../tests/fixtures/add_ons/conformance/README.md) is the
vertical slice: one add-on `acme.conformance` carrying a stylesheet, a service and a custom element,
with the application `ui/App.tsx` using the service and overriding one rule. Its README is the
worked accessibility note. `tests/unit/add_on_conformance/` generates the project with the real
`tessera_codegen` CLI at build time, applies `tessera_apply_add_ons`, and links the native service
and element sources into `add_on_conformance_tests`. The test (ctest `add_on_conformance`) checks:

- the generated `services.d.ts`, `elements.d.ts`, base-header service include/id static assert and
  both generated stylesheet tables;
- the add-on sheet applying its `.conformance-panel` geometry (240 x 96), its 44 px action target,
  and losing an equal-key override in the same `@layer acme-conformance` to the application sheet
  (96 x 16);
- a real tap on the generated Button reaching the add-on's `ConformanceServiceImpl::pulse()` and
  updating the counter text, plus a deterministic automation snapshot of the live tree;
- the add-on element registering through `ElementSceneHost` with its manifest focusable flag,
  `CustomElement` kind, 50% semantics value, `Slider` role, Enter/Space activation emitting
  `select`, updated label/value semantics and an automation snapshot, followed by clean detach;
- the stylesheet's reduced-motion rule and touch-target declaration are present as documented.

On Windows the PR lane names `add_on_conformance_tests` in its `--target` list and includes
`add_on_conformance` in its ctest `-R` filter; both lanes pass the executable to
`scripts/check_static_link.py` (Linux allowlist and Windows allowlist steps).

## 5. Diagnostics

All Extension API diagnostics are one `tessera.json:1:1: CODE: text` line on stderr with exit code
1 unless marked warning. The full table is in add-on-manifest-v1 "Check and diagnostics"; the
codes an add-on author is most likely to hit are `TESSERA_PACKAGE_REQUIRES`,
`TESSERA_PACKAGE_COLLISION`, `TESSERA_PACKAGE_RESERVED_ID`, `TESSERA_PACKAGE_RESERVED_LAYER`,
`TESSERA_PACKAGE_PATH`, `TESSERA_PACKAGE_CONTRIBUTION_MISSING`, the capability codes
(`TESSERA_ADDON_CAPABILITY_UNGRANTED` error, `TESSERA_ADDON_CAPABILITY_UNUSED` warning,
`TESSERA_PACKAGE_CAPABILITY_UNKNOWN`), and the TSX service checks `TESSERA_CG_SERVICE_UNDECLARED`,
`TESSERA_CG_SERVICE_NOT_INTERFACE`, `TESSERA_CG_SERVICE_ID_MISMATCH`. Element and shader readers
keep their own `TESSERA_ELEMENT_MANIFEST_*` and `TESSERA_SHADER_MANIFEST_*` codes.

## 6. Implementation status

| Piece | State |
|---|---|
| Extension API version header, framework version, `// tessera: extension` marker, public-API baseline `extension` lines | Landed (ADR-082 slice 5) |
| `requires.tessera` / `requires.extensionApi` range comparison against the compiler versions | Landed (slice 5), `TESSERA_PACKAGE_REQUIRES` |
| Add-on manifest schema, merged services/elements registries, stylesheet/asset/shader/native merge and CMake integration | Landed (slices 1, 3, 4) |
| Capability diagnostics and audit-aid wording | Landed (slice 6) |
| Conformance fixture (element, service, stylesheet), dual-lane build, link-graph check, automation test, a11y notes | Landed (slice 7), `tests/fixtures/add_ons/conformance/`, ctest `add_on_conformance` |
| Custom-element TSX and pipeline resolution of add-on shader ids | Not yet (custom-element compiler slices) |
| Runtime add-on spike (tier 3) | Dropped for V1 (owner, 2026-12-30, #1126); ADR-082 section 6 |

## 7. Tests and gates

- `tests/unit/add_on_manifest_tests.cpp`, `add_on_manifest_cli_tests.cpp`: schema and `requires`
  ranges, including `requires.extensionApi` accepted/rejected against `kExtensionApiVersion*`.
- `tests/unit/add_on_merge_cli_tests.cpp`, `add_on_resources_cli_tests.cpp`: merged registries,
  collision and reserved namespace diagnostics, generated typings/tables.
- `tests/unit/add_on_capabilities_tests.cpp`: capability vocabulary, grants and warnings.
- `tests/unit/add_on_conformance/`: the reference fixture above (ctest `add_on_conformance`).
- Public API: `python3 -B scripts/check_public_api.py --check` requires an approved baseline diff
  for any `extension` line or marked declaration; docs/specs changes pass `scripts/check_docs.py`.

## 8. Versioning of this spec

Adding an optional field, a diagnostic or a compatible surface item is not a spec version change;
changing the meaning of a rule, moving a header out of the extension set, or tightening a
conformance requirement is a new spec version and a matching Extension API version bump (section 2).
