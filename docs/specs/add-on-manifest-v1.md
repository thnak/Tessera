# Add-on manifest `tessera-package.json` v1

Status: V1, ADR-082 slice 1 ([ADR-082](../../decisions/ADR-082-add-on-packages-and-extension-api.md)
sections 2 and 3). It reads and validates the fields below and merges `services` and `elements` into the
project registries (see [Merging](#merging-services-and-elements) and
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
  "capabilities": ["storage", "network"]
}
```

| Field | Type | Rule |
|---|---|---|
| `name`, `version` | string | As in package-manifest-v1; `name` equals the `tessera.json` `packages` entry |
| `requires` | object | Keys `tessera` and `extensionApi`, each `X.Y.Z` or `^X.Y.Z` (the `packages[].version` grammar). Any other key is an error |
| `contributes` | object | Each key is one contribution kind (below). Any other key is an error |
| `native` | object | Reserved. Keys `sources` and `include`, arrays of paths; `sources` may end in a `*` glob. Read, not compiled, in this slice |
| `capabilities` | array | Reserved. Distinct lowercase names (`[a-z][a-z0-9-]*`). The vocabulary is checked by a later slice |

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
| `TESSERA_PACKAGE_REQUIRES` | `requires` is not an object, has an unknown key, or a range is not a string `X.Y.Z` or `^X.Y.Z` |
| `TESSERA_PACKAGE_CONTRIBUTION_KIND` | A `contributes` key is not a contribution kind |
| `TESSERA_PACKAGE_CONTRIBUTION_TYPE` | `contributes` is not an object; a list kind is not an array; a single-file kind is not a string; an entry is not a string |
| `TESSERA_PACKAGE_PATH` | A path breaks the rules above |
| `TESSERA_PACKAGE_DUPLICATE` | One list names the same normalized path, or the same capability, twice |
| `TESSERA_PACKAGE_CONTRIBUTION_MISSING` | A `contributes` path does not exist under the package root |
| `TESSERA_PACKAGE_NATIVE` | `native` is not an object, has an unknown key, or `sources`/`include` is not an array of paths |
| `TESSERA_PACKAGE_CAPABILITY` | `capabilities` is not an array of lowercase names |
| `TESSERA_PACKAGE_COLLISION` | A service id or name, or an element id, is declared twice across the application and its add-ons |
| `TESSERA_PACKAGE_RESERVED_ID` | An add-on service id starts with `tessera.` |
| `TESSERA_ELEMENT_MANIFEST_SYNTAX`, `_VERSION`, `_TYPE`, `_DUPLICATE` | An `elements.json` is malformed, has `elementsVersion` other than 1, an unknown prop or payload type, or repeats an id, prop or event name |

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
making the add-on's `native.include` reachable is slice 4.

## Implementation status

| Piece | State |
|---|---|
| Parse and validate the fields above (`tools/codegen/add_on_manifest.*`, `add_on_load.*`) | Landed (slice 1); the typed result is `LoadedAddOn` |
| `requires` ranges compared with the compiler and Extension API versions | Not yet: the grammar is checked; the comparison needs the `kExtensionApiVersion*` header (slice 5) |
| Merge services and elements into the registries; id collisions; the reserved `tessera.*` namespace; `services.d.ts` and `elements.d.ts` across packages (`add_on_merge.*`, `elements_manifest.*`) | Landed (slice 3) |
| Stylesheets, assets, shaders; native sources | Not yet (slice 4 and later) |
| `capabilities` against `tessera.json` grants | Not yet (slice 6) |

## Tests

`tests/unit/add_on_manifest_tests.cpp` covers the parser: a full manifest, a plain package, and one
case per code. `tests/unit/add_on_manifest_cli_tests.cpp` runs the driver over a fixture package:
no manifest, a plain manifest, a valid add-on, a missing contribution, an unknown kind, a path escape,
a malformed range and a name mismatch. `tests/unit/elements_manifest_tests.cpp` covers the elements
reader and typings; `tests/unit/add_on_merge_cli_tests.cpp` runs a fixture add-on with a service and an
element end to end (TSX use, both `.d.ts` files, determinism, each collision and error code).

## Versioning

Adding an optional field or a contribution kind is not a version change; changing the meaning of a
field, or accepting today's errors differently, is a new spec version.
