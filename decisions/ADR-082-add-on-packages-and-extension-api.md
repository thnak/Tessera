# ADR-082: Add-ons: build-time extension packages, a versioned Extension API, and a runtime sandbox spike

- Status: Accepted
- Date: 2026-11-29
- Area: app-framework
- Issues: none
- Evidence: Accepted for tiers 1 and 2; add-on commits and slices 1-7 landed (`tests/unit/add_on_conformance`, [add-on-manifest-v1.md](../docs/specs/add-on-manifest-v1.md)); the tier 3 spike (slice 8) is dropped for V1 (owner, 2026-12-30, #1126).
- Related: [ADR-012](ADR-012-static-linking.md) (static linking, item 7: no plugin ABI in V1),
  [ADR-024](ADR-024-native-first-boundaries.md) (item 5: no dynamic plugin ABI or native module
  loading; item 7: bridge rules), [ADR-028](ADR-028-custom-native-elements.md) (custom native
  elements), [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning, community backends: the
  pattern reused here), [ADR-050](ADR-050/README.md) (services),
  [ADR-047](ADR-047-component-library-layers-and-design-language.md) (library layers),
  [ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md) (custom hooks),
  [package-manifest-v1](../docs/specs/package-manifest-v1.md),
  [custom-elements-v1](../docs/specs/custom-elements-v1.md),
  [services-manifest-v1](../docs/specs/services-manifest-v1.md),
  [permissions-v1](../docs/specs/permissions-v1.md), [versioning-v1](../docs/specs/versioning-v1.md)
- Terms: an **add-on** is a Tessera package (package-manifest-v1) that, besides TSX, contributes typed
  items to the application it is added to. A **contribution** is one such item (an element, a
  service, a shader, a stylesheet, an asset). The **Extension API** is the set of public headers,
  manifests and compiler rules an add-on may rely on, with its own version number. A **runtime
  add-on** is code loaded after the application was built.
- History: Accepted (2026-11-29, owner) for tiers 1 and 2; tier 3 stays a spike (section 6) and is decided by a later ADR. On 2026-12-30 the owner dropped that spike (implementation slice 8) for V1 (#1126). Owner decisions of 2026-11-29: the audience is application developers who add an add-on at build time; tiers 1 and 2 are V1; the open questions are answered in "Resolved questions" below.

## Context

The owner wants third parties, and users, to extend Tessera without the framework team writing every
integration. Much of the mechanism exists, in pieces:

| Seam | Where | What it extends |
|---|---|---|
| Package | `tessera.json` `packages`, `tessera-package.json` | TSX components, CSS, version check |
| Custom native element | `ui/elements.json` + C++ class (ADR-028) | native rendering, custom shaders, input |
| Service | `ui/services.json` + `useService<T>()` (ADR-050) | platform and app capabilities behind an interface |
| Backend | RHI + `shader_id` + conformance suite (ADR-049) | a GPU API |
| Custom hook | compile-time inlining (ADR-065) | reusable stateful logic |

Three things are missing. A package is only a directory of TSX: it cannot carry the manifests, native
sources, shaders or assets of the seams above, so an add-on today is "copy files into five places".
There is no declared **Extension API**: nothing says which headers and manifest fields an add-on may
rely on, or when they break (only the RHI has a version, ADR-049). And there is no position on code
loaded at run time: ADR-012 item 7 and ADR-024 item 5 close it for V1 and say it reopens when a
concrete requirement appears.

## Decision

### 1. Tiers

| Tier | Scope | Status |
|---|---|---|
| 1. Build-time add-ons | A package carries contributions; the compiler merges them; everything is statically linked | V1 direction |
| 2. Extension API | Public, versioned contract (headers, manifests, compiler rules, conformance) for tier 1 | Specified in V1, extended after |
| 3. Runtime add-ons | Code loaded after build | **Not decided.** A spike measures it (section 6); ADR-012 item 7 and ADR-024 item 5 stay in force |

No dynamic plugin ABI, `dlopen`, or runtime native loading is introduced by this ADR.

### 2. An add-on is a package with `contributes`

`tessera-package.json` keeps `name` and `version` (package-manifest-v1) and gains optional fields.
Adding optional fields is not a version change of that spec; a package without them stays a plain
package.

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

| Field | Rule |
|---|---|
| `requires.tessera`, `requires.extensionApi` | `X.Y.Z` or `^X.Y.Z`, same grammar as `packages[].version`; an unmet range stops the build before parsing sources |
| `contributes.*` | Each key is one contribution kind (section 3). An unknown key is an error, so a typo cannot drop a contribution silently (the rule of services-manifest-v1 section 2) |
| `native` | Sources compiled into the application; public headers only (section 5) |
| `capabilities` | What the add-on may ask of the host (section 4) |

### 3. Contribution kinds in V1

`components` (TSX), `stylesheets` (tokens, themes, `@layer` content), `elements` (ADR-028 manifest
entries), `services` (ADR-050 interfaces and their manifest), `shaders` (new `shader_id` entries, the
ADR-049 manifest rules), `assets` (icons, fonts). The compiler reads each add-on's manifests and merges
them into the same registries the application's own manifests feed; there is no second registry.

- **Ids are reverse-DNS and unique** across the project (the rule `services[].id` already has). A
  collision is a build error naming both packages; there is no override order.
- **The application stays in control.** An add-on is active only if listed in `tessera.json`
  `packages`. A future `tessera add <package>` edits that file; it does not change resolution.
- **Not in V1, reserved:** compiler passes, lint rules and CLI commands (tooling add-ons), Studio
  panels, devtools and MCP tools. They need their own bridge rules (ADR-024 item 7) and are separate
  decisions.

### 4. Capabilities

An add-on declares `capabilities`; the application's `tessera.json` states which it grants.
`capabilities` names platform access in the vocabulary of permissions-v1 (this ADR adds none). A
declared-but-ungranted capability is a build error; an add-on that calls a service it did not declare
is a compiler diagnostic where the call is visible (`useService`), and a review item in native code.
Build-time capabilities are a **review and audit aid, not a sandbox**: native add-on code runs with the
application's full rights. The documentation says so in the same place it describes the field.

### 5. The Extension API and its version

- **Surface.** Headers under `include/tessera/**` that the spec marks `extension`, the manifest
  schemas of section 3, and the compiler rules for `useService`, custom elements and shaders. Internal
  headers (`src/`, `detail/`) are never part of it (versioning-v1 section 4).
- **Version.** `kExtensionApiVersionMajor` and `kExtensionApiVersionMinor` in one header, the pattern of
  `rhi/version.hpp`. A breaking change moves the major, an additive one the minor, a comment-only change
  neither. An add-on states the range it was built against in `requires.extensionApi`.
- **Compatibility is source-level.** No binary compatibility is promised; an add-on is rebuilt with
  the application (static linking, ADR-012).
- **Native code rules.** Same as framework code: C++23, no RTTI or hidden allocation on frame paths,
  exceptions only at boundaries, never block the UI thread. Third-party libraries an add-on links are
  static and permissively licensed (ADR-012 item 3); they enter the application's
  `THIRD_PARTY_NOTICES` generation, and the add-on manifest names their license.
- **Conformance.** A new `add-on conformance` set, in the spirit of the ADR-049 backend suite: the add-on
  builds on the Windows and Linux lanes, passes the link-graph check, ships a golden or automation test
  for each visual contribution, and documents role, keyboard and focus behavior and reduced motion for
  each component (the bar ADR-032 sets for the bundled library). A package that passes may say so in
  its manifest; the framework keeps no list of third parties and owns none of their code (the policy
  split ADR-049 already makes).

### 6. Runtime add-ons: a spike, not a decision

**Dropped for V1** (owner, 2026-12-30, #1126): the spike will not be run for V1. The scope below is what a
later spike would measure; ADR-012 item 7 and ADR-024 item 5 stay in force.

The owner asked for a measured prototype before deciding anything about code loaded at run time.
Scope of the spike:

- **Add-on kind:** data, services and behavior, and UI through **slots** (section 6.1). A run-time
  add-on that emits arbitrary native rendering or scene objects is out of scope: it would bypass the
  compiler's static model.
- **Candidates:** (a) a WebAssembly sandbox with a capability-based host API; (b) an out-of-process
  add-on over a narrow, versioned protocol (the devtools and headless-automation protocols are the
  precedent). A C ABI with `dlopen` is excluded: it conflicts with ADR-012 and gives no isolation.
  The Wasm runtimes to evaluate (for example wasm3, WAMR, wasmtime) are candidates only; licenses and
  sizes are to be verified, none is chosen.
- **Interface definition:** evaluate the WebAssembly component model and WIT for the host API. One WIT
  file generates typed bindings for both sides, which gives the value-struct, versioned boundary of
  ADR-024 item 7 without a hand-written serializer; Zed uses it for its extensions (prior art below).
  To verify before choosing: binding generation for a **C++ host**, which runtimes implement the
  component model, and the size and license cost. The fallback is a hand-written C-level host API
  with value structs.
- **Where it lives:** a proof of concept under `tools/poc/`, off by default, not linked into production
  targets, so the ADR-012 link-graph check and ADR-024 "no plugin loader in production binaries" stay
  true.
- **What it must report:**
  1. binary-size and startup delta;
  2. cost per host call, and whether any call is needed on the frame path (ADR-024 item 3 forbids it);
  3. determinism: the same add-on under the headless harness and goldens gives the same result;
  4. no UI-thread blocking, bounded memory and time, a defined failure mode when an add-on traps or
     hangs (error model: errors as values, ADR-024 item 7);
  5. license compatibility with MIT and static linking;
  6. what the host API would have to look like for the services and behavior add-ons above.
  7. for UI add-ons: cost from an add-on event to the applied patch, patch size for a typical panel,
     and frame time with and without an active add-on slot.
- **Outcome:** a new ADR that either amends ADR-012 item 7 and ADR-024 item 5 with a bounded exception,
  or records that run-time add-ons stay out. This ADR does not amend them.

#### 6.1 One model for UI add-ons: slots, a declarative tree, two delivery modes

UI add-ons get **one** authoring surface and **one** host API, not one API per technique. The four
techniques discussed (host-drawn contribution points, a declarative tree in a slot, shipped IR run by an
evaluator, an isolated drawing surface) collapse as follows:

| Piece | Shared by every case |
|---|---|
| Authoring | TSX plus the `contributes` manifest (section 2) |
| Host API | services and capabilities (ADR-050, section 4) |
| UI attachment | a **slot** the application declares, with the list of components it accepts |
| Delivery | **build time**: generated C++, statically linked (tier 1) · **run time**: a declarative tree, or IR, inside the sandbox |

- **Contribution points are slots with a fixed shape.** A menu slot accepts only `MenuItem`; a sidebar
  slot accepts a tree of allowed components. The application decides how open each slot is. The tree
  is built by the host from its own compiled components, so theme, layout, focus and accessibility stay
  the host's.
- **Shipped IR is a producer of the same tree,** not a new API: the add-on author writes the same TSX
  and the compiler targets a portable form instead of C++. It is evaluated in the spike only if the
  existing evaluator is close to a general IR runner; it would make IR a public, versioned format,
  which it is not today (versioning-v1 section 3).
- **An isolated surface reuses the ADR-028 element manifest,** with a sandboxed implementation that
  draws into its own texture. It loses shared layout, theme and accessibility and is for canvas-like
  add-ons only.
- An add-on written to these rules can be delivered in either mode: full speed and features at build
  time, limited to granted slots and capabilities at run time.

The run-time tree needs a small builder in production, a bounded exception to ADR-024 item 1 that the
spike must justify with numbers: it runs only when add-on state changes, never per frame.

#### 6.2 State ownership and the message protocol (run time)

| State | Owner | Why |
|---|---|---|
| Domain state (data, results, add-on settings) | add-on | it is the add-on's logic |
| Transient UI state (focus, scroll, animation, text being typed, hover) | host | the host renders; crossing the boundary per key press or scroll frame breaks ADR-024 item 3 |

A text field is edited by the host and its value is sent on commit or after a debounce. Default
assumption: the add-on owns its domain state and must provide `snapshot()` and `restore()` for state
restoration, hot reload and crash recovery; the host-owned alternative is not pursued (resolved question 6).

Messages are two-way and asynchronous, never synchronous calls:

- **host → add-on:** events keyed by stable ids with value payloads (`click(itemId)`,
  `submit({field: value})`), lifecycle (mount, unmount, suspend), service results;
- **add-on → host:** a new tree or a keyed patch, and service calls within granted capabilities.

Rules (ADR-024 items 4 and 7): no UI objects across the boundary, only value structs and ids; the UI
thread never waits for an add-on; patches are batched and applied at a frame boundary, each with a
sequence number so the host drops stale ones; an add-on that is slow, traps or hangs leaves the last
tree in place behind an error boundary in its slot, and the application keeps running.

Transport follows the candidate: in-process Wasm (preferred for UI add-ons) is a host-API call plus a
value copy across the sandbox; out-of-process is real IPC and suits non-UI add-ons only, because the
round trip makes UI feel slow.

## Consequences

### Positive

- Most "extend the framework" needs are met without touching ADR-012 or ADR-024: one package, one
  manifest, static linking, deterministic builds.
- Third parties get a stated contract and a version, so a header edit no longer breaks them silently.
- The framework team owns the contract and its conformance suite, not the add-ons.

### Negative / risks

- The Extension API is a new compatibility promise; pre-1.0 it may break on a minor, stated in the
  migration note (versioning-v1 section 6).
- Build-time capabilities are not a security boundary; an untrusted add-on is untrusted code in the
  application. A signed registry does not change that.
- Merging manifests adds compiler work: id collisions, error locations that point into the add-on,
  and `services.d.ts` / `elements.d.ts` generation across packages.
- The spike can end with "no", and run-time add-ons then stay out of scope.

## Alternatives considered

### Prior art

Checked on 2026-11-29 against the projects' own documentation; VS Code is from general knowledge and
not re-checked.

| | Qt | Zed (built on GPUI) | VS Code | This ADR |
|---|---|---|---|---|
| Build-time plugins | yes: the same plugin links statically with `Q_IMPORT_PLUGIN`, generated by the build system | no | no | yes, tier 1 |
| Run-time plugins | native shared library through `QPluginLoader`, cast to an interface by the meta-object system | Rust compiled to Wasm (`wasm32-wasip2`), host contract in WIT | separate extension-host process, two-way RPC | spike only (section 6) |
| Run-time UI from a plugin | yes (QML extension plugins register QML types), no isolation | not yet: extensions add languages, debuggers, MCP servers, themes, icon themes; UI customization is stated as future work | contribution points drawn by the host; arbitrary UI only in a Webview (an isolated surface) | host-drawn contributions first; isolated surface as the exception |
| Who owns plugin state | the plugin, shared objects in-process | the extension (a Rust struct behind the `Extension` trait) | the extension, in its own process | the add-on (resolved question 6) |
| Contract version | interface id string, by convention with a version suffix (`.../1.0`) | `zed_extension_api` crate version, compatibility table per Zed version | `engines.vscode` range | `requires.extensionApi` (section 5) |
| Isolation | none | extensions may not touch the environment except through the extension API | process boundary | none at build time; sandbox only if the spike succeeds |

What this ADR takes from them: Qt's static-plugin path is tier 1; Zed's split between declarative files
(themes, grammars, snippets) and Wasm for procedural code is the shape of the spike, and Zed shipping
non-UI extensions first matches the order chosen here; VS Code shows that host-drawn contribution
points cover most UI needs and that an add-on drawing arbitrary UI ends up in an isolated surface.
Qt's run-time model (native ABI, no isolation) is what ADR-012 and ADR-024 exclude.

Sources: [How to Create Qt Plugins](https://doc.qt.io/qt-6/plugins-howto.html),
[`<QtPlugin>`](https://doc.qt.io/qt-6/qtplugin.html),
[`QQmlEngineExtensionPlugin`](https://doc.qt.io/qt-6/qqmlengineextensionplugin.html),
[Developing Zed extensions](https://zed.dev/docs/extensions/developing-extensions.html),
[Life of a Zed Extension: Rust, WIT, Wasm](https://zed.dev/blog/zed-decoded-extensions),
[`zed_extension_api`](https://docs.rs/zed_extension_api).

### Rejected or deferred options

- **Dynamic C ABI plugins.** Rejected for now: conflicts with ADR-012 and ADR-024, no isolation, no
  ABI stability, LGPL and relink concerns.
- **An embedded scripting language for add-ons.** Rejected: ADR-024 item 2 forbids a production
  scripting runtime; Wasm would be the only form considered, and only through the spike.
- **No Extension API; add-ons use any public header.** Rejected: the first header edit breaks them,
  which is the problem ADR-049 solved for backends.
- **A framework-run registry in V1.** Deferred: signing, review and hosting are policy and cost
  decisions, and tier 1 works without them (open question 1).

## Resolved questions (owner, 2026-11-29)

1. **Registry and signing:** post-V1. Tier 1 needs neither.
2. **Capabilities:** enforced by the compiler (section 4) and documented as an audit aid, not a sandbox.
3. **Namespace:** `tessera.*` is reserved for first-party packages; a third-party package using it is a
   build error. Community packages use their own reverse-DNS prefix.
4. **Tooling contributions** (lint rules, compiler passes, CLI commands): reserved keys, not in V1.
5. **Backend add-ons:** keep the ADR-049 path; a backend is not a `contributes` kind.
6. **Run-time add-on state (spike):** the add-on owns its domain state and must provide `snapshot()`
   and `restore()` (section 6.2). The host-owned alternative is not measured unless this fails.
7. **Versioning:** [versioning-v1](../docs/specs/versioning-v1.md) section 4 names headers marked
   `extension` as the Extension API surface (section 5).

## Follow-up

- First code slice (landed on its branch, pending merge): parse and validate `requires`, `contributes`
  and the reserved `native` and `capabilities` in `tessera-package.json`
  ([add-on-manifest-v1](../docs/specs/add-on-manifest-v1.md), `tools/codegen/add_on_manifest.*`). Merge
  code goes in new files, not `module_lowering.cpp` (already 579 lines, over the code-style file limit).
- Slice 4 (landed on its branch): merge `stylesheets`, `assets`, `shaders` and the `native` paths
  (`tools/codegen/add_on_resources.cpp`, `add_on_shaders.cpp`, `add_on_emit.cpp`,
  `cmake/TesseraAddOns.cmake`), tested end to end by a fixture add-on.
- `docs/specs/add-on-manifest-v1.md` (manifest, merge rules, diagnostics) and
  `docs/specs/extension-api-v1.md` (surface, version, conformance) landed (slices 1 and 5/7).
- Slices 3-7 landed: merged services/elements, stylesheets/assets/shaders/native, `kExtensionApiVersion*`
  and the `extension` marker, capabilities, and the conformance fixture
  (`tests/fixtures/add_ons/conformance/`, `tests/unit/add_on_conformance/`, ctest `add_on_conformance`).
  Still open: custom-element TSX/pipeline resolution of add-on shader ids (custom-element slices) tracked on
  issue #1126. The runtime spike (section 6) is dropped for V1.
