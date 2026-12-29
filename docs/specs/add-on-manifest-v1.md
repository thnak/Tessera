# Add-on manifest `tessera-package.json` v1

Status: V1, ADR-082 slices 1, 3 and 4 ([ADR-082](../../decisions/ADR-082-add-on-packages-and-extension-api.md)
sections 2 and 3). It reads and validates the fields below, merges `services` and `elements` into the
project registries (see [Merging](#merging-services-and-elements)) and merges `stylesheets`, `assets`,
`shaders` and the `native` paths (see [Stylesheets, assets, shaders and native
sources](#stylesheets-assets-shaders-and-native-sources) and
[Implementation status](#implementation-status)). Terms (add-on, contribution) are
defined in the ADR; IR is in the [glossary](../reference/glossary.md).

An **add-on** is a package ([`package-manifest-v1.md`](package-manifest-v1.md)) whose manifest also
declares what it contributes to the application. A manifest with only `name` and `version` stays a
plain package: adding optional fields is not a version change of that spec.

## Manifest

```json
{
  "name": "acme.charts-extra",
  "version": "0.3.0",
  "requires": { "tessera": "^0.1.0", "extensionApi": "^1.0.0" },
  "contributes": {
    "components": ["src/"],
    "stylesheets": ["style/charts.css"],
    "elements": "ui/elements.json",
    "services": "ui/services.json",
    "shaders": "shaders/manifest.json",
    "assets": ["icons/"]
  },
  "native": { "sources": ["native/*.cpp"], "include": ["native/include"] },
  "capabilities": ["camera", "location"]
}
```

| Field | Type | Rule |
|---|---|---|
| `name`, `version` | string | As in package-manifest-v1; `name` equals the `tessera.json` `packages` entry |
| `requires` | object | Keys `tessera` and `extensionApi`, each `X.Y.Z` or `^X.Y.Z` (the `packages[].version` grammar). Any other key is an error |
| `contributes` | object | Each key is one contribution kind (below). Any other key is an error |
| `native` | object | Keys `sources` and `include`, arrays of paths; `sources` may use `*` in the last segment. Compiled into the application and put on its include path (slice 4) |
| `capabilities` | array | Distinct lowercase names (`[a-z][a-z0-9-]*`), each a permission id of permissions-v1 section 3 (`camera`, `microphone`, `location`, `notifications`, `photo-library`, `file-access`) |

Fields this table does not define are ignored **at the top level only**, so later versions can add
metadata (package-manifest-v1 "Manifest"). Inside `requires`, `contributes` and `native` an unknown key
is an error, so a typo cannot drop a contribution or a version check silently (the rule of
[services-manifest-v1](services-manifest-v1.md) section 2). Duplicate JSON keys are a
`TESSERA_PACKAGE_MANIFEST` error from the decoder.

## Contribution kinds

| Key | Value | Contributes |
|---|---|---|
| `components` | array of paths | TSX files or directories |
| `stylesheets` | array of paths | CSS files (tokens, themes, `@layer` content) |
| `elements` | one path | an ADR-028 element manifest ([`custom-elements-v1.md`](custom-elements-v1.md)) |
| `services` | one path | an ADR-050 services manifest ([`services-manifest-v1.md`](services-manifest-v1.md)) |
| `shaders` | one path | a shader manifest ([`shader-manifest-v1.md`](shader-manifest-v1.md)) |
| `assets` | array of paths | icons, fonts: files or directories |

Reserved future kinds (compiler passes, lint rules, CLI commands, Studio panels, devtools, MCP tools;
ADR-082 section 3) are **not** accepted: they are unknown keys until a spec defines them. Tier 3
(run-time add-ons) adds no field.

## Paths

A path is relative to the package root, in POSIX form. It is rejected (`TESSERA_PACKAGE_PATH`) when it
is empty, absolute, contains `:` or a backslash, a control character, an empty segment (`a//b`), a
`..` segment, or names nothing (`.`). A `.` segment is dropped and a trailing `/` (a directory) is
kept, so `./src/` and `src/` are the same entry. `*` is allowed only in the last segment of
`native.sources`. The path of every `contributes` entry must exist under the package root.

## Check and diagnostics

The driver reads the manifest of every configured package that has one, after the version check of
package-manifest-v1 and before parsing any source. The first failure, in document order, stops the run
with exit code 1 and one message `tessera.json:1:1: CODE: text`. A manifest without any add-on field
is not an add-on and is skipped; a package without a manifest is never read.

| Code | When |
|---|---|
| `TESSERA_PACKAGE_MANIFEST` | Not JSON or not an object, lacks a string `name` or an `X.Y.Z` `version`, names another package than `tessera.json` maps |
| `TESSERA_PACKAGE_REQUIRES` | `requires` is not an object, has an unknown key, or a range is not a string `X.Y.Z` or `^X.Y.Z`; or `requires.tessera` / `requires.extensionApi` is not satisfied by the compiler / Extension API version (`include/tessera/extension/version.hpp`). The unmet check runs per add-on right after the name check and before the contribution paths, so the message names the package, the key, the range and the actual version |
| `TESSERA_PACKAGE_CONTRIBUTION_KIND` | A `contributes` key is not a contribution kind |
| `TESSERA_PACKAGE_CONTRIBUTION_TYPE` | `contributes` is not an object; a list kind is not an array; a single-file kind is not a string; an entry is not a string |
| `TESSERA_PACKAGE_PATH` | A path breaks the rules above |
| `TESSERA_PACKAGE_DUPLICATE` | One list names the same normalized path, or the same capability, twice |
| `TESSERA_ASSET_MANIFEST` | `--asset-manifest` names a file that cannot be read (the application's `tessera_embed_assets` manifest) |
| `TESSERA_PACKAGE_CONTRIBUTION_MISSING` | A `contributes` path, a shader source, a `native.sources` pattern (no match) or a `native.include` directory does not exist under the package root |
| `TESSERA_PACKAGE_NATIVE` | `native` is not an object, has an unknown key, or `sources`/`include` is not an array of paths |
| `TESSERA_PACKAGE_CAPABILITY_UNKNOWN` | A capability is not a permission id of permissions-v1 section 3 (error) |
| `TESSERA_ADDON_CAPABILITY_UNGRANTED` | The add-on declares a capability the application's `tessera.json` `permissions` does not list (error; names the service, shader or native contributions that could use it) |
| `TESSERA_ADDON_CAPABILITY_UNUSED` | A capability is accepted but the add-on contributes no service, shader or native code (warning) |
| `TESSERA_PACKAGE_CAPABILITY` | `capabilities` is not an array of lowercase names |
| `TESSERA_PACKAGE_COLLISION` | A service id or name, an element id, a shader id or an asset name is declared twice across the application and its add-ons |
| `TESSERA_PACKAGE_RESERVED_ID` | An add-on service or shader id starts with `tessera.` |
| `TESSERA_PACKAGE_RESERVED_LAYER` | An add-on stylesheet writes `@layer tessera-ui` or a layer under it |
| `TESSERA_PACKAGE_ASSET_NAME`, `TESSERA_PACKAGE_ASSET_LIMIT` | An asset name is outside `[A-Za-z0-9._/+@~()\[\]/]` (the offending character is named; see [`project-config-v1.md`](project-config-v1.md) `assets.images`); the add-ons contribute more than 4096 asset files |
| `TESSERA_PACKAGE_SHADER_ID`, `TESSERA_PACKAGE_SHADER_SOURCE` | A shader id is not reverse-DNS lowercase (`acme.glow`); a Vulkan source does not end in `.vert`, `.frag` or `.comp` |
| `TESSERA_SHADER_MANIFEST_INVALID` | A shader manifest fails `tessera_schema` validation; the message carries its code token and JSON path |
| `TESSERA_CSS_READ`, `TESSERA_CSS_SYNTAX` | As for the application's own stylesheets: an add-on stylesheet cannot be read, or has an unterminated string |
| `TESSERA_ELEMENT_MANIFEST_SYNTAX`, `_VERSION`, `_TYPE`, `_DUPLICATE` | An `elements.json` is malformed, has `elementsVersion` other than 1, an unknown prop or payload type, or repeats an id, prop or event name |
| `TESSERA_ELEMENT_SHADER_UNKNOWN` | An element's `shaders`/`pipeline.shader` names a reverse-DNS id that no add-on contributes |
| `TESSERA_ELEMENT_SHADER_OWNER` | An add-on's element references a shader contributed by a different add-on (the application's own elements may reference any add-on shader) |
| `TESSERA_ELEMENT_SHADER_STAGE` | The referenced add-on shader has no vertex or no fragment SPIR-V source; a custom-element pipeline needs both |
| `TESSERA_ELEMENT_SHADER_WGSL_ONLY` | The referenced add-on shader has no Vulkan source (`sources.vulkan` is required by the shader schema, so this is a guard on the native-lane rule rather than a currently reachable manifest) |
| `TESSERA_ELEMENT_SHADER_WGSL_MISSING` | An element that supports WebGPU (no `platforms`, or the list includes `webgpu`) references a shader with no `sources.webgpu`; the WebGPU lane has no module to register. Mark a Vulkan-only element with `platforms` to allow it |

`TESSERA_PACKAGE_VERSION` stays the code of package-manifest-v1 (a `packages[].version` requirement
that is malformed or unmet).

## Merging services and elements

After the add-on manifests are read, the driver builds the registries one run compiles against: the
project's `ui/services.json` and `ui/elements.json` first, then each add-on's `contributes.services`
and `contributes.elements` in `packages` order. There is one registry per kind, not one per package, so
`useService<T>()` in the application resolves `T` against an add-on's service exactly as against its own.

| Rule | Result |
|---|---|
| A service `id` or `name`, or an element `id`, already declared by the application or an earlier add-on | `TESSERA_PACKAGE_COLLISION`, naming both providers (`the application` or `package \`name\``); there is no override order |
| An add-on service `id` under `tessera.` | `TESSERA_PACKAGE_RESERVED_ID`; the namespace belongs to the framework |
| A contributed manifest that does not read or parse | the reader's own code (`TESSERA_SVC_MANIFEST_*`, `TESSERA_ELEMENT_MANIFEST_*`) with the project-relative file |

`services.d.ts` is generated from the merged services manifest. `elements.d.ts` is generated from the
merged elements: one props interface per element (a prop without a `default` is required, an event
`select` is `onSelect`) and one `CustomElement` declaration that checks `element` against them. It is
written only when at least one element exists. The elements reader (`elements_manifest.*`) checks the
id, `cppClass`, `source`, and the types of props and payloads; pipeline, render and shader fields are
left to the custom-element compiler slice. A service `cpp.header` of an add-on is emitted as written:
`cmake/TesseraAddOns.cmake` puts the add-on's `native.include` on the application's include path.

## Stylesheets, assets, shaders and native sources

Slice 4 merges the remaining contribution kinds, in `packages` order, after services and elements. The
application keeps control: a name is never overridden, and a clash is `TESSERA_PACKAGE_COLLISION`
naming both packages.

| Kind | Merge rule | Output |
|---|---|---|
| `stylesheets` | Each file is read, checked for a lexical error and compiled like an application stylesheet. The sheets join the cascade **before** the application's own, in package order then list order, so an equal cascade key is won by the application. They are application-origin CSS, not library CSS: an add-on has its own layers, and `@layer tessera-ui` (and anything nested in it) belongs to the first-party library, so writing it is `TESSERA_PACKAGE_RESERVED_LAYER` | `<module>_add_on_stylesheets.hpp`: `<module>_add_on::kEmbeddedStylesheets`, the table `AppHost::register_embedded_stylesheets` takes. The application registers the add-on table followed by `<module>::kEmbeddedStylesheets` in one call, because a call replaces the earlier registration |
| `assets` | A file is one asset; a directory is every file under it, sorted. The logical name is the package-root-relative path (`icons/a.svg`), compared ignoring ASCII case so a Windows checkout cannot differ from Linux. A name outside `[A-Za-z0-9._/+@~()\[\]/]` cannot be embedded (the refusal names the offending character; the charset is stated normatively in [`project-config-v1.md`](project-config-v1.md) under `assets.images`). The application's own assets live in its own embed manifest and are composed with `ComposedAssetBundle`; an add-on asset whose name the application manifest lists (case-insensitively) is `TESSERA_PACKAGE_COLLISION` naming the manifest, so neither side silently shadows the other | the build embeds the files as `<target>_add_on_assets::bundle()` (`tessera_embed_assets`) |
| `shaders` | The file is a [shader manifest](shader-manifest-v1.md) validated by `tessera_schema`; source paths are relative to it. An id (the entry `name`) is reverse-DNS: two or more dot-separated `[a-z][a-z0-9]*` segments, `tessera.` reserved. The framework's own ids have no dot, so they cannot clash. Vulkan GLSL is compiled by `glslc`; WGSL (`sources.webgpu`) is embedded and registered with the WebGPU shader table | `<module>_add_on_shaders.hpp`: `kShaderId_<id>`, the SPIR-V arrays `glslc` writes, `kShaderIds` and `kShaderModules` (id plus words, the shape `rhi::PipelineDesc::shader_id` and the SPIR-V path consume), plus `kWgslModules` (id, WGSL text and the manifest's entry points) and `register_wgsl_shaders(webgpu::ShaderRegistry&)` |
| `native` | Every `sources` pattern must match a file and every `include` must be a directory | sources and include directories of the application target |

No shader is compiled at run time: `glslc` runs in the application's build (`-mfmt=c`, one
`add_on_shaders/<id>/<source>.spv.inc` per source), as the framework's own shaders do. WGSL sources
are embedded at build time too (one raw string per entry, the manifest's entry-point names kept), so
the Wasm lane registers the same table with `webgpu::ShaderRegistry` and no runtime shader file or
translation is involved. Element manifests may then name an add-on shader by id: the custom-element
compiler resolves it at build time (issue #1137) into the generated registry, which names
`kShaderId_<id>` and the `kSpirv_<id>_<source>` arrays, so the element's `rhi::PipelineDesc` uses
the same id + SPIR-V path every other pipeline uses (see [custom-elements-v1](custom-elements-v1.md)
section 3). The shader manifest's `vertexLayout` is packed in ascending location order (the schema
records no offsets or stride) and becomes the pipeline's vertex layout; the element's vertex buffer
must match it.

### Build integration

The generated app `CMakeLists.txt` includes `cmake/TesseraAddOns.cmake` when the project is built against a
framework checkout (`TESSERA_SOURCE_DIR`); an installed SDK ships the module and `find_package(Tessera)`
loads it, so both routes build add-ons the same way. It reads `tessera.json` and each package manifest with
`string(JSON)` at configure time, so no generated file is needed before configuring:
`tessera_add_on_files` returns the generated headers (the `OUTPUT` of the codegen rule) and the add-on files
(its `DEPENDS`), and `tessera_apply_add_ons(<target>)` adds the native sources and include directories, one
`glslc` rule per shader source and the asset embed. The codegen driver is the validator; the module only
reads what it accepted. A project that also embeds its own assets passes the same `name = path` manifest it
gives `tessera_embed_assets` to `tessera_codegen --asset-manifest`, so a duplicate name fails the codegen
rule rather than being resolved first-bundle-wins at run time.

## Capabilities

Capabilities are a **review and audit aid, not a sandbox**: native add-on code runs with the
application's full rights, and a service or shader is not isolated either. The check only makes the
declaration visible. The application accepts a capability by listing the same id in its
`permissions` (permissions-v1 section 7); the add-on does not gain the permission by declaring it.

## Implementation status

| Piece | State |
|---|---|
| Parse and validate the fields above (`tools/codegen/add_on_manifest.*`, `add_on_load.*`) | Landed (slice 1); the typed result is `LoadedAddOn` |
| `requires` ranges compared with the compiler and Extension API versions; `kExtensionApiVersion*` header; the `extension` marker in the public-API gate | Landed (slice 5) |
| Merge services and elements into the registries; id collisions; the reserved `tessera.*` namespace; `services.d.ts` and `elements.d.ts` across packages (`add_on_merge.*`, `elements_manifest.*`) | Landed (slice 3) |
| Stylesheets, assets, shaders; native sources; the generated headers and `cmake/TesseraAddOns.cmake` (`add_on_resources.cpp`, `add_on_shaders.cpp`, `add_on_emit.cpp`) | Landed (slice 4); WGSL `sources.webgpu` is embedded and registered with `webgpu::ShaderRegistry` (follow-up #1137) |
| Custom-element pipelines naming an add-on shader id | Landed (issue #1137): the reference is validated against the merged table (`TESSERA_ELEMENT_SHADER_*` codes) and resolved into `ElementManifest::shader_pipeline` (`kShaderId_`/`kSpirv_` symbols); `element::pipeline_desc` builds the `rhi::PipelineDesc`. Lavapipe golden `tests/gpu/vulkan/custom_element_shader_golden_tests.cpp`. The same reference resolves for WebGPU into the embedded `kWgsl_` module + entry points and the `webgpu::ShaderRegistry` table; a WebGPU-capable element with a WGSL-less shader is `TESSERA_ELEMENT_SHADER_WGSL_MISSING` |
| `capabilities` against the permissions vocabulary and `tessera.json` `permissions` (`add_on_capabilities.*`) | Landed (slice 6); see Capabilities below |
| Conformance fixture: one add-on carrying an element, a service and a stylesheet, dual-lane build, link-graph check, automation test, a11y notes (`tests/fixtures/add_ons/conformance/`, ctest `add_on_conformance`) | Landed (slice 7); see [extension-api-v1](extension-api-v1.md) section 4 |

## Tests

`tests/unit/add_on_manifest_tests.cpp` covers the parser: a full manifest, a plain package, and one
case per code. `tests/unit/add_on_manifest_cli_tests.cpp` runs the driver over a fixture package:
no manifest, a plain manifest, a valid add-on, a missing contribution, an unknown kind, a path escape,
a malformed range and a name mismatch. `tests/unit/elements_manifest_tests.cpp` covers the elements
reader and typings; `tests/unit/add_on_merge_cli_tests.cpp` runs a fixture add-on with a service and an
element end to end (TSX use, both `.d.ts` files, determinism, each collision and error code).
`tests/unit/add_on_resources_cli_tests.cpp` does the same for a fixture add-on carrying a stylesheet, assets, a
shader and native sources (package order, the generated headers, every slice-4 code), including an
add-on name colliding with the application's `--asset-manifest` in both spelling directions.
`tests/fixtures/add_ons/wgsl/` and `tests/unit/add_on_wgsl/` (ctest `add_on_wgsl`) generate a
shader header with the real CLI and run its `register_wgsl_shaders` against a
`webgpu::ShaderRegistry`: the embedded WGSL text, the manifest entry points and idempotent
registration are checked on the native lane. `tests/unit/add_on_element_shader_cli_tests.cpp`
(ctest `add_on_element_shader_cli`) runs the real CLI over a fixture whose element references an
add-on shader: the generated `elements.g.cpp` names the header's `kShaderId_`/`kSpirv_` symbols and
packed layout, and the unknown, cross-add-on, no-graphics-source and WGSL-less (for a WebGPU-capable
element) references each stop the run with their `TESSERA_ELEMENT_SHADER_*` code; a Vulkan-only
element naming a WGSL-less shader still resolves. `tests/unit/add_on_element_wgsl/` (ctest
`add_on_element_wgsl`) generates the same fixture's registry and shader header and resolves the
element's `shader_id` through `webgpu::ShaderRegistry` to the embedded WGSL module and its entry
points. `tests/fixtures/add_ons/shader/` and
`tests/gpu/vulkan/custom_element_shader_golden_tests.cpp` (ctest `custom_element_shader_golden`,
lavapipe) compile the fixture GLSL with `glslc`, resolve the reference through the real CLI, drive
the element through `ElementSceneHost::render_tick`, and pin the offscreen pixels in
`tests/golden/gpu/custom_element_shader/uvquad.png`.
`tests/cmake/add_ons/` (ctest `add_ons_cmake`, needs `glslc`) configures and builds a standalone fixture app
through `TesseraAddOns.cmake`: the native source links, `glslc` writes SPIR-V and the asset bundle holds the
files.
`tests/fixtures/add_ons/conformance/` and `tests/unit/add_on_conformance/` (ctest `add_on_conformance`) are the
slice-7 conformance fixture: one add-on with a stylesheet, a service and an element, generated by the real
CLI, built through `tessera_apply_add_ons` on both lanes, checked by the link-graph gate, and exercised by an
automation test and accessibility notes; see [extension-api-v1](extension-api-v1.md) section 4 and the fixture
README. `scripts/ci/new_project_capture.py --add-on` adds an add-on to a `tessera new` scaffold and builds the
unedited project, against a checkout or an installed SDK (`--sdk-prefix`, the form CI runs in
`new-project-capture`): the stylesheet reaches the captured frame, the asset is in the executable, the
shader is compiled and the native source runs.

## Versioning

Adding an optional field or a contribution kind is not a version change; changing the meaning of a
field, or accepting today's errors differently, is a new spec version.
