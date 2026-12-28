# Architecture Decision Records

The repository is the single source of truth. An owner decision may be recorded temporarily in an
issue, but the first change for that issue moves it into an ADR or a decision register here.

ADR **metadata is mutable and decision text is immutable**. Status, date, area, related issues,
supersede/amend links and the evidence line may be updated in place. The Context, Decision,
Consequences and Alternatives text changes only through a new ADR that supersedes or amends it.

V1 is the first release. A feature is in V1 unless the ADR or spec that owns it says otherwise;
see the [glossary](../docs/reference/glossary.md) entry V1 for the full definition.

## Metadata

Every ADR (a single `decisions/ADR-NNN-short-title.md` file, or a folder
`decisions/ADR-NNN-short-title/README.md` with a `## Parts` table) starts with an
`# ADR-NNN: Title` heading followed by a bullet metadata block. Machine fields are single-line:

- **Status**: one of **Proposed** (direction not yet accepted), **Accepted** (decision in force,
  implementation incomplete or a non-code policy), **Implemented** (the V1 behavior or artifact the
  decision names is on `main`), **Deferred** (deliberately outside V1 or waiting on a stated
  trigger), **Superseded** (replaced by a later ADR), **Withdrawn** (dropped without replacement).
- **Date**: the decision date, ISO `YYYY-MM-DD` (the original date stays when metadata is revised).
- **Area**: one subsystem: `animation`, `app-framework`, `compiler`, `components`, `design-time`,
  `governance`, `layout`, `media`, `platform`, `rendering`, `runtime`, `styling`, `tooling`.
- **Issues**: comma-separated GitHub issue/PR numbers (`#123, #456`), or `none`.
- **Supersedes** / **Superseded-by**: comma-separated ADR ids. `Supersedes` is whole-ADR
  replacement, so the pair is two-sided: the target has `Status: Superseded` and lists the
  replacing ADR in `Superseded-by`. A partial replacement is `Amends`, not `Supersedes`.
- **Amends**: comma-separated ADR ids whose decisions this ADR modifies in part; the target keeps
  its status and the generated graph records the reversed "amended by" edge.
- **Evidence**: one line linking to the code, test, gate, owner record or design note that proves
  the status.

Free fields (`Related`, `Terms`, `History`, `File name`, ...) may wrap onto indented lines.
`Related` ADR links and the relation fields generate the dependency graph; `History` keeps the
wording of an earlier status line when one is replaced. The generated index table and graph below,
and the per-area decision lists in [registers/README.md](registers/README.md), are maintained by
`scripts/gen_adr_index.py --write`; do not edit generated blocks by hand. The
`decisions` gate (`scripts/check_decisions.py`) validates the schema, rejects broken metadata
links, one-sided supersede links, cycles, duplicate/legacy status lines and stale generated blocks.

ADRs keep the decision, not the design: aim for Context, Decision, Consequences and Alternatives in
about 150 lines; design material belongs in `docs/design/` and is linked. The documentation hard
limit (600 lines) still applies until a long ADR is split into a design note and a shorter record.

## Decision registers

[registers/README.md](registers/README.md) indexes the per-area decision registers. Each register
is one living page per subsystem area (`Area` metadata): it lists the ADRs in force for that area
generated from their metadata (status plus supersede/amend links, so supersession chains do not
need to be walked) and carries that area's open questions and recorded decisions moved from the
old repo-wide register. Update an open-question entry in its area register in the same change that
answers it in the source spec or design note.

## Index

<!-- generated:adr-index:start -->
| ADR | Title | Status | Area |
|---|---|---|---|
| [ADR-001](ADR-001-vulkan-1-3-baseline.md) | Vulkan 1.3 as the native rendering baseline | Implemented | rendering |
| [ADR-002](ADR-002-webgpu-dawn-for-wasm.md) | WebGPU (Dawn) for design-time Wasm, separate from the Vulkan backend | Implemented | rendering |
| [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) | Thin RHI plus a batched 2D renderer | Implemented | rendering |
| [ADR-004](ADR-004-buy-vector-path-rasterization.md) | Buy vector path rasterization (ThorVG or Skia Graphite), do not write it in V1 | Implemented | rendering |
| [ADR-005](ADR-005-yoga-layout-adapter.md) | Yoga for Flexbox, with a small Grid subset | Superseded | layout |
| [ADR-006](ADR-006-text-stack.md) | Text stack — FreeType, HarfBuzz, SheenBidi, ICU | Implemented | rendering |
| [ADR-007](ADR-007-compiler-ir.md) | A neutral IR between JSX and C++ codegen | Implemented | compiler |
| [ADR-008](ADR-008-protected-regions-and-manifest.md) | Protected regions, binding manifest, and idempotent merging | Superseded | compiler |
| [ADR-009](ADR-009-deterministic-headless-golden-tests.md) | Deterministic headless golden tests on a software rasterization path | Implemented | tooling |
| [ADR-010](ADR-010-macos-via-moltenvk-deferred.md) | macOS through MoltenVK, deferred from V1 | Superseded | platform |
| [ADR-011](ADR-011-shader-authoring-and-cross-compilation.md) | Shader authoring and cross-compilation (Vulkan SPIR-V + WebGPU WGSL) | Implemented | rendering |
| [ADR-012](ADR-012-static-linking.md) | Static linking is a hard requirement | Implemented | governance |
| [ADR-013](ADR-013-project-license-mit.md) | Project license is MIT | Implemented | governance |
| [ADR-014](ADR-014-project-config-format.md) | Project configuration is a versioned `tessera.json` plus a C++ API | Implemented | governance |
| [ADR-015](ADR-015-code-style-build-cache.md) | Code style and build-cache-friendly translation units | Implemented | governance |
| [ADR-016](ADR-016-stylesheet-engine.md) | Stylesheet engine — full CSS syntax with staged semantics | Implemented | styling |
| [ADR-017](ADR-017-input-and-fixed-step-runtime.md) | Input handler and fixed-step runtime loop | Implemented | runtime |
| [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) | Dirty rendering, frame pacing, and display refresh | Implemented | runtime |
| [ADR-019](ADR-019-power-aware-runtime.md) | Power-aware runtime defaults; no full-load game loop | Implemented | runtime |
| [ADR-020](ADR-020-window-resize-and-lifecycle.md) | Window resize, DPI, and lifecycle separation | Implemented | platform |
| [ADR-021](ADR-021-async-runtime.md) | Async/await runtime; never block the UI thread | Implemented | runtime |
| [ADR-022](ADR-022-diagnostics-and-profiling.md) | Structured diagnostics, tracing, and profiling | Implemented | runtime |
| [ADR-023](ADR-023-os-event-normalization-and-foldables.md) | OS event normalization and foldable metrics | Implemented | platform |
| [ADR-024](ADR-024-native-first-boundaries.md) | Native-first boundaries; no production bridges | Accepted | governance |
| [ADR-025](ADR-025-error-boundaries.md) | Error boundaries and exception isolation | Implemented | runtime |
| [ADR-026](ADR-026-deep-links-and-external-activation.md) | Deep links and external activation | Implemented | platform |
| [ADR-027](ADR-027-agent-automation-and-audits.md) | Numeric automation IDs, headless harness, and Lighthouse-style audits | Implemented | tooling |
| [ADR-028](ADR-028-custom-native-elements.md) | Custom native elements, low-level rendering, and element input | Implemented | rendering |
| [ADR-029](ADR-029-interaction-completeness.md) | Interaction completeness: text editing, scrolling, overlays, forms | Implemented | components |
| [ADR-030](ADR-030-app-platform-completeness.md) | App-platform completeness: navigation, restore, shell, i18n, accessibility, data | Accepted | app-framework |
| [ADR-031](ADR-031-production-tooling-and-distribution.md) | Production tooling and distribution | Accepted | tooling |
| [ADR-032](ADR-032-bundled-component-library.md) | Bundled component library and design tokens | Implemented | components |
| [ADR-033](ADR-033-app-completeness-gap-resolutions.md) | App-completeness gap resolutions | Accepted | app-framework |
| [ADR-034](ADR-034-interaction-and-overscroll-animation.md) | Interaction animation and overscroll effects | Implemented | animation |
| [ADR-035](ADR-035-view-transitions.md) | View transitions (global UI transitions) | Implemented | animation |
| [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md) | Own JSX/TSX front end and a React-like (not React-identical) model | Implemented | compiler |
| [ADR-037](ADR-037-self-contained-wasm-designer.md) | Self-contained Wasm designer engine with picker and style editing | Implemented | design-time |
| [ADR-038](ADR-038-cpp23-baseline.md) | C++23 language baseline | Implemented | governance |
| [ADR-039](ADR-039-lowercase-html-tags-accepted.md) | Lowercase HTML tags are accepted as aliases of the intrinsic elements | Implemented | compiler |
| [ADR-040](ADR-040-generated-base-and-developer-class.md) | Generated base class plus developer-owned class instead of protected regions | Implemented | compiler |
| [ADR-041](ADR-041-layout-observation.md) | Layout observation, a layout read model, and container queries second | Implemented | layout |
| [ADR-042](ADR-042-jsx-startup-surface.md) | A declarative JSX startup surface with a framework-provided loading screen | Accepted | app-framework |
| [ADR-043](ADR-043-launch-modes-and-state-reuse.md) | Launch modes and state reuse | Accepted | app-framework |
| [ADR-044](ADR-044-system-window-chrome-in-v1.md) | Window chrome policy in V1: system by default, Windows client-side title bar opt-in | Implemented | platform |
| [ADR-045](ADR-045-browser-hosted-studio.md) | Browser-hosted designer studio and a stdio MCP adapter | Implemented | design-time |
| [ADR-046](ADR-046-web-target-for-demos.md) | Web (Wasm + WebGPU) as a secondary target for running apps in the browser | Implemented | platform |
| [ADR-047](ADR-047-component-library-layers-and-design-language.md) | Component library layers, theme versioning, design language and coverage | Implemented | components |
| [ADR-048](ADR-048-precompiled-embedded-stylesheets.md) | Precompiled stylesheets embedded as versioned blobs, with a defined cascade order | Implemented | styling |
| [ADR-049](ADR-049-backend-extensibility.md) | Backend extensibility: RHI versioning, shader sources for non-Vulkan backends, community backends | Implemented | rendering |
| [ADR-050](ADR-050/README.md) | Application-framework layer above the UI runtime (lifecycle, services, task scopes, app state, native render surfaces) | Implemented | app-framework |
| [ADR-051](ADR-051-ir-record-types-and-record-values.md) | IR record types and record values (object-literal defaults) | Implemented | compiler |
| [ADR-052](ADR-052-networking-platform-stacks.md) | Networking uses the platform HTTP stacks behind one `fetch`-shaped interface | Implemented | app-framework |
| [ADR-053](ADR-053-native-metal-backend.md) | macOS and iOS use a native Metal backend (supersedes ADR-010 items 2, 3 and 5) | Implemented | rendering |
| [ADR-054](ADR-054-studio-front-end-react-vite.md) | The studio front end is a React 19 + Vite application over the static Wasm host page | Implemented | design-time |
| [ADR-055](ADR-055-studio-mock-services.md) | Design-time mock services are TypeScript project files run in a sandboxed studio worker | Implemented | design-time |
| [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) | Generated components update only what changed: dependency masks, and children are scheduled, never called | Implemented | compiler |
| [ADR-057](ADR-057-vector-paths-thorvg-default-and-exit.md) | Vector paths — ThorVG on by default, with a measured exit to an in-house rasterizer | Implemented | rendering |
| [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) | Porting a React + Vite project: four compatibility classes, and a typing budget | Accepted | compiler |
| [ADR-059](ADR-059-html-tags-supported-not-rejected.md) | HTML tags are supported or approximated, not rejected | Implemented | compiler |
| [ADR-060](ADR-060-studio-services-in-web-workers.md) | Studio services run as Wasm modules in Web Workers behind one UI-agnostic protocol | Accepted | design-time |
| [ADR-061](ADR-061-compiler-owned-formatter.md) | The compiler owns formatting: one canonical printer, `tessera fmt` | Implemented | compiler |
| [ADR-062](ADR-062-studio-dock-library-flexlayout-react.md) | The studio dock uses flexlayout-react behind our own layout model | Implemented | design-time |
| [ADR-063](ADR-063-browser-matching-user-agent-defaults.md) | Default styles reproduce the browser's look as far as possible; exceptions are named | Implemented | styling |
| [ADR-064](ADR-064-astryx-style-component-system.md) | The first-party UI library follows Astryx's system design: catalogue, anatomy, theme model and behavior hooks | Proposed | components |
| [ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md) | Custom hooks are accepted in V1 by compile-time inlining | Proposed | compiler |
| [ADR-066](ADR-066-react-core-additions-for-v1.md) | React core additions for V1 | Proposed | compiler |
| [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md) | Pending UI: `useResource`, `Suspense`, transitions, deferred values and `lazy` | Implemented | app-framework |
| [ADR-068](ADR-068-clip-state-in-a-storage-buffer.md) | Clip state in a storage buffer: arbitrary clip shapes for `clip-path` | Implemented | rendering |
| [ADR-069](ADR-069-awaitable-declares-no-resume.md) | An awaitable declares when its frame will never resume | Implemented | runtime |
| [ADR-070](ADR-070-frame-arena-not-pmr.md) | A custom frame arena, not `std::pmr` | Implemented | runtime |
| [ADR-071](ADR-071-gpu-compute-tile-rasterizer.md) | A GPU compute tile rasterizer for vector paths | Accepted | rendering |
| [ADR-072](ADR-072-rhi-copy-buffer-to-texture.md) | RHI 1.17, copy a buffer into a texture inside a command list | Implemented | rendering |
| [ADR-073](ADR-073-window-presets-in-project-config.md) | Window presets declared in tessera.json | Proposed | platform |
| [ADR-074](ADR-074-stylesheet-environment-w3c-names-and-tessera-prefix.md) | Stylesheet environment: W3C names where they exist, `--tessera-` names where they do not | Implemented | styling |
| [ADR-075](ADR-075-fetch-shim-and-query-layer.md) | Server data in TSX: a `fetch` shim and a query layer, both over the one net client | Accepted | app-framework |
| [ADR-076](ADR-076-per-fragment-gradients.md) | Per-fragment gradients, RHI 1.20 | Implemented | rendering |
| [ADR-077](ADR-077-tessera-cli-design-time.md) | One `tessera` command for design time: verbs over the existing drivers, a native `watch` loop, no second engine | Proposed | tooling |
| [ADR-078](ADR-078-secret-storage-platform-keystore.md) | Secret storage: a SecretStore over the platform keystore, no insecure fallback | Implemented | platform |
| [ADR-079](ADR-079-html-table-layout-engine.md) | HTML tables are a carrier-based layout engine over the grid seam | Implemented | layout |
| [ADR-080](ADR-080-conditional-instance-keeps-state.md) | A conditional component instance keeps its state (keep-alive branch slots) | Proposed | compiler |
| [ADR-081](ADR-081-declarative-overlay-element.md) | Overlays open from TSX through a declarative `<Overlay>` element anchored by a `ref` | Implemented | compiler |
| [ADR-082](ADR-082-add-on-packages-and-extension-api.md) | Add-ons: build-time extension packages, a versioned Extension API, and a runtime sandbox spike | Accepted | app-framework |
| [ADR-083](ADR-083-persistent-frame-target.md) | Persistent frame target, composited into the swapchain | Superseded | rendering |
| [ADR-084](ADR-084-native-d3d12-backend.md) | Windows gets a native Direct3D 12 backend (Tier 3 first) | Implemented | rendering |
| [ADR-085](ADR-085-typed-style-values.md) | Typed style values and property ids, parsed at prepare time and in generated code | Implemented | styling |
| [ADR-086](ADR-086-symbols-not-strings.md) | Identifiers are symbols, not strings, in the production runtime | Accepted | runtime |
| [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) | Dormant subtrees and automatically windowed lists | Proposed | runtime |
| [ADR-088](ADR-088-build-time-style-resolution.md) | Style resolved at build time for statically known structure | Proposed | styling |
| [ADR-089](ADR-089-structure-journal.md) | A structure journal replaces the process-wide structure epoch | Proposed | runtime |
| [ADR-090](ADR-090-no-imperative-animation-apis.md) | No imperative browser timing or animation API | Implemented | animation |
| [ADR-091](ADR-091-in-app-drag-and-drop.md) | In-app drag and drop is Tessera-native; the OS is used only at the edge | Accepted | runtime |
| [ADR-092](ADR-092-structured-image-sources.md) | Structured image sources for `<picture>` | Implemented | media |
| [ADR-093](ADR-093-developer-authored-native-subtree.md) | Developer-authored native subtree for a component of known anatomy | Implemented | rendering |
| [ADR-094](ADR-094-fluent-cpp-view-builder.md) | A fluent C++ view builder over `ui::Node` | Proposed | runtime |
| [ADR-095](ADR-095-park-removed-list-rows.md) | A keyed list parks the rows it removes and revives them when the key returns | Implemented | runtime |
| [ADR-096](ADR-096-yoga-maintained-fork.md) | Yoga is a maintained fork inside the repository | Superseded | layout |
| [ADR-097](ADR-097-compiler-analysis-and-pass-pipeline.md) | A named analysis and pass pipeline between IR validation and codegen | Accepted | compiler |
| [ADR-098](ADR-098-image-load-events.md) | Deferred image load events (`Image onLoad` / `onError`) | Implemented | media |
| [ADR-099](ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md) | glTF 3D viewer and an additive RHI 3D extension | Accepted | media |
| [ADR-100](ADR-100-compiler-gaps-from-wave-c.md) | Expression-language and TSX gaps that wave C hit | Implemented | compiler |
| [ADR-101](ADR-101-raster-map-component.md) | A raster Map component over a tile-source seam, with no bundled tiles and no network in the engine | Implemented | media |
| [ADR-102](ADR-102-compute-and-device-dataflow-services.md) | Device and compute apps are C++ services with bounded dataflow; frames reach the UI as handles, never as TSX values | Accepted | runtime |
| [ADR-103](ADR-103-record-typed-component-props.md) | Record-typed component props (object literals on a component reference) | Implemented | compiler |
| [ADR-104](ADR-104-timers-and-async-in-effects.md) | Timers and async work inside `useEffect` | Implemented | runtime |
| [ADR-105](ADR-105-router-guards-and-query.md) | Router guards, query params and Navigate: a blocker on the controller, a query on the entry, navigate-on-mount as a component | Implemented | app-framework |
| [ADR-106](ADR-106-i18n-shim-namespaces-typed-keys-defaults.md) | The i18n shim gains namespaces, literal-union keys, default values and an i18next catalog import | Implemented | app-framework |
| [ADR-107](ADR-107-forms-bridge-react-hook-form-zod.md) | react-hook-form and zod bridge for forms | Implemented | app-framework |
| [ADR-108](ADR-108-typed-data-layer-runtime.md) | The typed data layer: queries, mutations and interceptors over `HttpService` and `DataStore` | Implemented | app-framework |
| [ADR-109](ADR-109-data-grid.md) | A data grid built from controlled TSX parts and plain C++ models, over the table roles | Implemented | components |
| [ADR-110](ADR-110-dom-browser-api-substitutes.md) | Typed substitutes for DOM and browser APIs | Implemented | compiler |
| [ADR-111](ADR-111-handler-language-gaps.md) | Handler and state language gaps for real-app ports | Implemented | compiler |
| [ADR-112](ADR-112-live-service.md) | `LiveService`: a live connection with topic observables, reconnect, polling fallback and query invalidation; an opt-in cookie jar | Accepted | app-framework |
| [ADR-113](ADR-113-dynamic-style-values-via-custom-properties.md) | Dynamic style values through CSS custom properties, and the sx classifier | Implemented | styling |
| [ADR-114](ADR-114-live-hub-tsx-surface.md) | The TSX surface of the live connection (`LiveHub`), typed topics, and the style-port follow-ups of ADR-113 | Implemented | app-framework |
| [ADR-115](ADR-115-use-mutation.md) | `useMutation` from TSX: a keyed-invalidating write through a service method, state cells for pending and error, a provider seam over `Mutation` | Implemented | app-framework |
| [ADR-116](ADR-116-router-i18n-completions.md) | Router and i18n completions: keyed blockers, typed query, unload guard, context/ordinal keys and the catalog commands | Implemented | app-framework |
| [ADR-117](ADR-117-map-chart-family-surface.md) | Map chart family surface, records and sample pack | Implemented | components |
| [ADR-118](ADR-118-persisted-state-use-storage.md) | Persisted state (`useStorage`, `useStorageJson`) and the remaining DOM substitutes | Implemented | app-framework |
| [ADR-119](ADR-119-platform-and-hardware-capabilities.md) | Platform and hardware capabilities: compile-time platform and backend, detect-once runtime hardware dispatch, one capability registry, per-ISA build options, variant manifest | Accepted | platform |
| [ADR-120](ADR-120-build-time-names-and-style-tables.md) | Build-time names and constexpr style tables | Accepted | runtime |
| [ADR-121](ADR-121-lazy-is-lazy-init.md) | `lazy` is lazy initialization, never code loading | Accepted | compiler |
| [ADR-122](ADR-122-generative-ui-sandbox.md) | Generative UI: a sandbox that evaluates model-written TSX | Proposed | design-time |
| [ADR-123](ADR-123-interaction-cost-independent-of-off-screen-rows.md) | Interaction cost does not depend on the rows outside the scrollport | Implemented | runtime |
| [ADR-124](ADR-124-promise-style-handler-apis.md) | Promise-style handler APIs in TSX and the lifetime Tessera manages for them | Accepted | compiler |
| [ADR-125](ADR-125-born-parked-rows.md) | Rows that start outside the window are born parked | Implemented | runtime |
| [ADR-126](ADR-126-stage-3d-scene-component.md) | Stage, a tiered 3D scene component with a declarative three.js-style TSX API | Proposed | rendering |
| [ADR-127](ADR-127-safety-profile.md) | Tessera safety profile | Proposed | governance |
| [ADR-128](ADR-128-pure-helper-modules.md) | Pure project helper modules by compile-time inlining | Proposed | compiler |
| [ADR-129](ADR-129-openapi-services.md) | OpenAPI to typed services at build time (no runtime spec parsing) | Proposed | app-framework |
| [ADR-130](ADR-130-app-identity.md) | App identity: display name, icon, id, publisher, description and categories in `app`, platform files generated from them | Implemented | tooling |
| [ADR-131](ADR-131-named-and-indexed-slots.md) | Named and indexed slots: element props, `{name}`, `{list[i]}` and slot forwarding | Implemented | compiler |
| [ADR-132](ADR-132-list-sort-in-tsx.md) | List sort in TSX expressions | Implemented | compiler |
| [ADR-133](ADR-133-multi-root-components.md) | Multi-root components: a component may return a fragment whose roots join the caller's parent | Implemented | compiler |
| [ADR-134](ADR-134-list-indexing.md) | List indexing and record lists as prop arguments | Implemented | compiler |
| [ADR-135](ADR-135-motion-timeline.md) | A declarative motion timeline for animated figures | Implemented | animation |
| [ADR-136](ADR-136-component-host-display-contents.md) | A component host is `display: contents` by default | Implemented | styling |
| [ADR-137](ADR-137-gpu-external-memory-interop.md) | Vendor-neutral GPU external memory and semaphore interop in the RHI; vendor compute stays in developer services | Proposed | rendering |
| [ADR-138](ADR-138-media-engine.md) | Media engine: framework-owned orchestration over two levels of providers (platform media providers and fine-grained codec providers), build-time extension, open image decoders, and the pressure recovery path for optional heavy services | Accepted | media |
| [ADR-139](ADR-139-element-transitions.md) | Element transitions in V1: `AnimatePresence` and `SharedElement` lower from TSX, commit state first, animate paint only, and stay bounded | Accepted | animation |
| [ADR-140](ADR-140-tsx-interpreter-tier.md) | A TSX interpreter tier: the evaluator becomes an opt-in production runtime that runs a superset of the compiled TSX subset, hosts compiled components, and serves generative UI, server widgets, plugins and hot reload under two trust profiles | Accepted | compiler |
| [ADR-141](ADR-141-css-import-scoped-sheets-isolation.md) | CSS `@import` resolved at build time, stylesheets attached to subtrees, a real isolation boundary for untrusted units, and typed style values before V1 | Accepted | styling |
| [ADR-142](ADR-142-process-platform-layer.md) | A process-level platform layer owns the event loop, displays, system events and OS services; `hal::Window` keeps only surface and input | Accepted | platform |
| [ADR-143](ADR-143-layout-formatting-contexts.md) | A formatting-context layer for layout: one `LayoutContext` interface, native flex and block replacing Yoga, grid and table as contexts, grid lanes as the proof | Accepted | layout |
| [ADR-144](ADR-144-menu-aim-hover-intent.md) | Menu-aim hover intent as a behavior hook, with a host-owned wake deadline | Implemented | components |
| [ADR-145](ADR-145-startup-caches-across-launches.md) | Caches for the next launch: build-time GPU textures and glyphs, pipeline cache blobs, a decoded-image disk tier and one shared `CacheStore` policy | Accepted | app-framework |
| [ADR-146](ADR-146-frame-graph-and-os-compositor.md) | A frame graph above the RHI replaces the four hand-written frame paths; OS compositor layers for special surfaces | Accepted | rendering |
| [ADR-147](ADR-147-disk-saturation-io-lanes-and-bounded-shutdown.md) | Responsiveness under disk saturation: bounded shutdown, cancellable I/O and I/O lanes | Accepted | runtime |
| [ADR-148](ADR-148-foundation-value-layer.md) | A foundation value layer below the style engine | Implemented | styling |
| [ADR-149](ADR-149-data-driven-generated-components.md) | Data-driven generated components | Proposed | compiler |
| [ADR-150](ADR-150-d3d11-and-old-device-fallback.md) | Old-device fallback: a reduced-feature Direct3D 11 backend, software fallback first | Proposed | rendering |
| [ADR-151](ADR-151-start-view-transition-in-handlers.md) | `startViewTransition` in a handler: an implicit `ViewTransitionHost` service | Accepted | compiler |
| [ADR-152](ADR-152-navigator-route-transitions.md) | `<Navigator>` sets the route-transition policy of a window | Accepted | compiler |
| [ADR-153](ADR-153-render-time-state-reads.md) | a handler reads the render-time value of state | Accepted | compiler |
| [ADR-154](ADR-154-async-status-timing-progress-hooks.md) | Loading state, elapsed time and progress are three opt-in hooks over one operation | Accepted | app-framework |
| [ADR-155](ADR-155-data-grid-footer-slot-and-variants.md) | `DataGrid` is a frame with a footer slot; paging lives in variant components | Accepted | components |
| [ADR-156](ADR-156-data-grid-editing.md) | Grid editing is a `GridEditor` with its own save queue; inline and dialog are two presentations | Proposed | components |
| [ADR-157](ADR-157-result-type.md) | A built-in `Result<T>` with four statuses, read by an exhaustive `match` | Accepted | compiler |
| [ADR-158](ADR-158-network-middleware.md) | A middleware chain around `HttpService`, shared by `send` and `submit` | Accepted | app-framework |
| [ADR-159](ADR-159-auth-session.md) | `AuthSession` owns session state, tokens and sign-out; the app implements sign-in | Accepted | app-framework |
| [ADR-160](ADR-160-option-collections.md) | Option lists report the query, select by id and share one virtualized listbox | Accepted | components |
| [ADR-161](ADR-161-data-grid-outline.md) | Grouped and tree grids are one flat outline of visible rows | Accepted | components |
<!-- generated:adr-index:end -->

## Dependency graph

Generated from each ADR's supersede/amend relations and the ADR links under `Related`; the arrow
direction is "references", so a line names the ADRs that entry builds on or relates to.

<!-- generated:adr-graph:start -->
- **ADR-001** (rendering): links ADR-002, ADR-003, ADR-009, ADR-011
- **ADR-002** (rendering): amended by ADR-046; links ADR-001, ADR-003, ADR-011
- **ADR-003** (rendering): amended by ADR-072, ADR-146; links ADR-001, ADR-002, ADR-004, ADR-009
- **ADR-004** (rendering): amended by ADR-057, ADR-071; links ADR-003, ADR-009
- **ADR-005** (layout): superseded by ADR-143; links ADR-003, ADR-006
- **ADR-006** (rendering): links ADR-003, ADR-005, ADR-009
- **ADR-007** (compiler): amended by ADR-025; links ADR-008, ADR-025
- **ADR-008** (compiler): superseded by ADR-040; links ADR-007
- **ADR-009** (tooling): links ADR-001, ADR-002, ADR-003, ADR-006
- **ADR-010** (platform): superseded by ADR-053; links ADR-001, ADR-002
- **ADR-011** (rendering): amended by ADR-049; links ADR-001, ADR-002, ADR-003
- **ADR-012** (governance): links ADR-001, ADR-002, ADR-004, ADR-010
- **ADR-013** (governance): links ADR-012
- **ADR-014** (governance): links ADR-007, ADR-008, ADR-012, ADR-013
- **ADR-015** (governance): amended by ADR-038; links ADR-008, ADR-012
- **ADR-016** (styling): amended by ADR-085, ADR-088; links ADR-005, ADR-009, ADR-014, ADR-017, ADR-018
- **ADR-017** (runtime): links ADR-003, ADR-009, ADR-016, ADR-018
- **ADR-018** (runtime): amended by ADR-083, ADR-087, ADR-089, ADR-146; links ADR-003, ADR-009, ADR-017
- **ADR-019** (runtime): links ADR-009, ADR-017, ADR-018
- **ADR-020** (platform): amended by ADR-083, ADR-142, ADR-146; links ADR-003, ADR-017, ADR-018, ADR-019, ADR-021
- **ADR-021** (runtime): amended by ADR-147; links ADR-017, ADR-018, ADR-020, ADR-022
- **ADR-022** (runtime): links ADR-009, ADR-018, ADR-019, ADR-021
- **ADR-023** (platform): links ADR-017, ADR-020, ADR-021, ADR-022
- **ADR-024** (governance): amended by ADR-046, ADR-086, ADR-140; links ADR-007, ADR-008, ADR-012, ADR-021, ADR-023
- **ADR-025** (runtime): amends ADR-007; links ADR-021, ADR-022, ADR-024
- **ADR-026** (platform): links ADR-020, ADR-023, ADR-025
- **ADR-027** (tooling): links ADR-009, ADR-017, ADR-022, ADR-025
- **ADR-028** (rendering): links ADR-001, ADR-007, ADR-011, ADR-024, ADR-027
- **ADR-029** (components): links ADR-007, ADR-017, ADR-018, ADR-025
- **ADR-030** (app-framework): links ADR-020, ADR-022, ADR-023, ADR-026, ADR-029
- **ADR-031** (tooling): links ADR-012, ADR-013, ADR-022, ADR-024, ADR-027
- **ADR-032** (components): amended by ADR-047; links ADR-029, ADR-030, ADR-031
- **ADR-033** (app-framework): links ADR-029, ADR-030, ADR-031, ADR-032
- **ADR-034** (animation): links ADR-029, ADR-033
- **ADR-035** (animation): links ADR-011, ADR-019, ADR-021, ADR-024, ADR-028, ADR-034
- **ADR-036** (compiler): amended by ADR-065; links ADR-007, ADR-016, ADR-024, ADR-025
- **ADR-037** (design-time): links ADR-002, ADR-007, ADR-008, ADR-012, ADR-022, ADR-024, ADR-036
- **ADR-038** (governance): amends ADR-015; links ADR-012, ADR-025
- **ADR-039** (compiler): amended by ADR-059; links ADR-036
- **ADR-040** (compiler): supersedes ADR-008; amended by ADR-086; links ADR-007, ADR-036, ADR-037, ADR-038
- **ADR-041** (layout): links ADR-005, ADR-016, ADR-017, ADR-018, ADR-036, ADR-037
- **ADR-042** (app-framework): links ADR-014, ADR-024, ADR-036, ADR-039
- **ADR-043** (app-framework): links ADR-019, ADR-020, ADR-021, ADR-042
- **ADR-044** (platform): no ADR links
- **ADR-045** (design-time): amended by ADR-054, ADR-055; links ADR-054, ADR-055
- **ADR-046** (platform): amends ADR-002, ADR-024; links ADR-003, ADR-009, ADR-012, ADR-017, ADR-021, ADR-037, ADR-040
- **ADR-047** (components): amends ADR-032; amended by ADR-064; links ADR-004, ADR-014, ADR-016, ADR-034, ADR-036, ADR-037, ADR-046
- **ADR-048** (styling): amended by ADR-085, ADR-088, ADR-141; links ADR-009, ADR-014, ADR-016, ADR-040, ADR-046, ADR-047
- **ADR-049** (rendering): amends ADR-011; links ADR-001, ADR-002, ADR-003, ADR-009, ADR-012, ADR-013, ADR-046
- **ADR-050** (app-framework): amended by ADR-138, ADR-142; links ADR-012, ADR-013, ADR-021, ADR-023, ADR-025, ADR-028, ADR-030, ADR-040, ADR-042, ADR-043, ADR-049
- **ADR-051** (compiler): no ADR links
- **ADR-052** (app-framework): links ADR-012, ADR-021, ADR-050
- **ADR-053** (rendering): supersedes ADR-010; links ADR-003, ADR-009, ADR-049
- **ADR-054** (design-time): amends ADR-045; links ADR-024, ADR-036, ADR-037, ADR-050, ADR-055
- **ADR-055** (design-time): amends ADR-045; links ADR-021, ADR-024, ADR-037, ADR-046, ADR-050, ADR-054
- **ADR-056** (compiler): links ADR-040
- **ADR-057** (rendering): amends ADR-004; amended by ADR-071; links ADR-003, ADR-009, ADR-012
- **ADR-058** (compiler): links ADR-024, ADR-036, ADR-039, ADR-050, ADR-051
- **ADR-059** (compiler): amends ADR-039; links ADR-036, ADR-058
- **ADR-060** (design-time): links ADR-024, ADR-045, ADR-054, ADR-055, ADR-061
- **ADR-061** (compiler): links ADR-024, ADR-036, ADR-058, ADR-060
- **ADR-062** (design-time): links ADR-054, ADR-060
- **ADR-063** (styling): links ADR-047
- **ADR-064** (components): amends ADR-047; links ADR-016, ADR-024, ADR-034, ADR-063
- **ADR-065** (compiler): amends ADR-036; links ADR-040, ADR-064
- **ADR-066** (compiler): links ADR-036, ADR-051, ADR-058
- **ADR-067** (app-framework): links ADR-021, ADR-036, ADR-050, ADR-064, ADR-065, ADR-121
- **ADR-068** (rendering): amended by ADR-076; links ADR-003, ADR-004, ADR-049, ADR-053
- **ADR-069** (runtime): links ADR-021, ADR-050
- **ADR-070** (runtime): no ADR links
- **ADR-071** (rendering): amends ADR-004, ADR-057; links ADR-068
- **ADR-072** (rendering): amends ADR-003; links ADR-049, ADR-068, ADR-071
- **ADR-073** (platform): links ADR-020, ADR-045
- **ADR-074** (styling): links ADR-023, ADR-073
- **ADR-075** (app-framework): links ADR-040, ADR-050, ADR-052, ADR-058, ADR-065, ADR-067
- **ADR-076** (rendering): amends ADR-068; links ADR-049
- **ADR-077** (tooling): links ADR-024, ADR-045, ADR-060, ADR-061
- **ADR-078** (platform): links ADR-012, ADR-021, ADR-025, ADR-050, ADR-052
- **ADR-079** (layout): links ADR-005, ADR-039, ADR-059
- **ADR-080** (compiler): amended by ADR-087; links ADR-036
- **ADR-081** (compiler): links ADR-029, ADR-036, ADR-080
- **ADR-082** (app-framework): links ADR-012, ADR-024, ADR-028, ADR-047, ADR-049, ADR-050, ADR-065
- **ADR-083** (rendering): superseded by ADR-146; amends ADR-018, ADR-020; links ADR-003, ADR-049
- **ADR-084** (rendering): links ADR-003, ADR-049, ADR-053
- **ADR-085** (styling): amends ADR-016, ADR-048; links ADR-086, ADR-089
- **ADR-086** (runtime): amends ADR-024, ADR-040; links ADR-085, ADR-089
- **ADR-087** (runtime): amends ADR-018, ADR-080; amended by ADR-125; links ADR-085, ADR-088, ADR-089
- **ADR-088** (styling): amends ADR-016, ADR-048; links ADR-040, ADR-063, ADR-085, ADR-086, ADR-087, ADR-089
- **ADR-089** (runtime): amends ADR-018
- **ADR-090** (animation): links ADR-019, ADR-024, ADR-028, ADR-034, ADR-035, ADR-041, ADR-058
- **ADR-091** (runtime): links ADR-018, ADR-019, ADR-087, ADR-090
- **ADR-092** (media): links ADR-051, ADR-059
- **ADR-093** (rendering): links ADR-028, ADR-040, ADR-047, ADR-086
- **ADR-094** (runtime): links ADR-024, ADR-040, ADR-050, ADR-056, ADR-088
- **ADR-095** (runtime): links ADR-080, ADR-087, ADR-089
- **ADR-096** (layout): superseded by ADR-143; links ADR-005, ADR-087, ADR-095
- **ADR-097** (compiler): links ADR-051, ADR-056, ADR-080, ADR-085, ADR-086, ADR-087, ADR-088, ADR-095
- **ADR-098** (media): links ADR-040, ADR-056, ADR-092
- **ADR-099** (media): links ADR-009, ADR-028, ADR-049, ADR-050, ADR-087
- **ADR-100** (compiler): links ADR-066, ADR-081
- **ADR-101** (media): links ADR-012, ADR-018, ADR-021, ADR-040, ADR-052, ADR-064
- **ADR-102** (runtime): links ADR-019, ADR-021, ADR-024, ADR-028, ADR-049, ADR-050, ADR-072, ADR-082
- **ADR-103** (compiler): links ADR-040, ADR-051, ADR-056, ADR-066
- **ADR-104** (runtime): links ADR-021, ADR-050, ADR-069, ADR-090
- **ADR-105** (app-framework): links ADR-040, ADR-050, ADR-058, ADR-075
- **ADR-106** (app-framework): links ADR-058
- **ADR-107** (app-framework): links ADR-029, ADR-058, ADR-075
- **ADR-108** (app-framework): links ADR-040, ADR-050, ADR-052, ADR-067, ADR-075
- **ADR-109** (components): amended by ADR-155; links ADR-064, ADR-075, ADR-087, ADR-100
- **ADR-110** (compiler): links ADR-024, ADR-041, ADR-064, ADR-065, ADR-090
- **ADR-111** (compiler): links ADR-050, ADR-051, ADR-066, ADR-100
- **ADR-112** (app-framework): links ADR-050, ADR-052, ADR-104, ADR-108
- **ADR-113** (styling): links ADR-016, ADR-056, ADR-064, ADR-085
- **ADR-114** (app-framework): links ADR-050, ADR-064, ADR-108, ADR-112, ADR-113
- **ADR-115** (app-framework): amended by ADR-157; links ADR-050, ADR-067, ADR-075, ADR-104, ADR-108
- **ADR-116** (app-framework): links ADR-050, ADR-105, ADR-106
- **ADR-117** (components): links ADR-101, ADR-103
- **ADR-118** (app-framework): links ADR-041, ADR-050, ADR-104, ADR-110
- **ADR-119** (platform): links ADR-019, ADR-020, ADR-049, ADR-050, ADR-102
- **ADR-120** (runtime): links ADR-016, ADR-048, ADR-085, ADR-086, ADR-088, ADR-110
- **ADR-121** (compiler): links ADR-067, ADR-080, ADR-087, ADR-118, ADR-120
- **ADR-122** (design-time): amended by ADR-140; links ADR-040, ADR-050, ADR-067, ADR-110, ADR-121
- **ADR-123** (runtime): links ADR-087, ADR-089, ADR-095
- **ADR-124** (compiler): amended by ADR-157; links ADR-021, ADR-025, ADR-050, ADR-075, ADR-080, ADR-087, ADR-104, ADR-108, ADR-111, ADR-115, ADR-121, ADR-122
- **ADR-125** (runtime): amends ADR-087; links ADR-095, ADR-096, ADR-121, ADR-123
- **ADR-126** (rendering): links ADR-009, ADR-019, ADR-028, ADR-040, ADR-049, ADR-083, ADR-087, ADR-090, ADR-099, ADR-119, ADR-120, ADR-122, ADR-124
- **ADR-127** (governance): links ADR-015, ADR-022, ADR-038, ADR-070, ADR-122
- **ADR-128** (compiler): links ADR-024, ADR-036, ADR-040, ADR-051, ADR-058, ADR-065, ADR-066
- **ADR-129** (app-framework): links ADR-024, ADR-050, ADR-052, ADR-075, ADR-104, ADR-108, ADR-115, ADR-124
- **ADR-130** (tooling): links ADR-009, ADR-012, ADR-014, ADR-031, ADR-044, ADR-057
- **ADR-131** (compiler): links ADR-040, ADR-047, ADR-058, ADR-066, ADR-080
- **ADR-132** (compiler): links ADR-024, ADR-036, ADR-066, ADR-111
- **ADR-133** (compiler): links ADR-040, ADR-047, ADR-064, ADR-080, ADR-131
- **ADR-134** (compiler): links ADR-051, ADR-066, ADR-103, ADR-111, ADR-131, ADR-132, ADR-133
- **ADR-135** (animation): links ADR-017, ADR-018, ADR-024, ADR-028, ADR-036, ADR-040, ADR-090
- **ADR-136** (styling): links ADR-040, ADR-047, ADR-063, ADR-133
- **ADR-137** (rendering): links ADR-011, ADR-012, ADR-013, ADR-021, ADR-024, ADR-049, ADR-050, ADR-082, ADR-102
- **ADR-138** (media): amends ADR-050; links ADR-012, ADR-024, ADR-082, ADR-092, ADR-102, ADR-119, ADR-137
- **ADR-139** (animation): links ADR-019, ADR-022, ADR-034, ADR-035, ADR-080, ADR-090
- **ADR-140** (compiler): amends ADR-024, ADR-122; links ADR-012, ADR-040, ADR-050, ADR-065, ADR-082, ADR-087, ADR-090, ADR-124
- **ADR-141** (styling): amends ADR-048; links ADR-016, ADR-085, ADR-086, ADR-122, ADR-140
- **ADR-142** (platform): amends ADR-020, ADR-050; links ADR-018, ADR-021, ADR-023, ADR-024
- **ADR-143** (layout): supersedes ADR-005, ADR-096; links ADR-018, ADR-041, ADR-079, ADR-087, ADR-123, ADR-125, ADR-136
- **ADR-144** (components): links ADR-018, ADR-020, ADR-021, ADR-064, ADR-081
- **ADR-145** (app-framework): links ADR-019, ADR-021, ADR-043, ADR-050
- **ADR-146** (rendering): supersedes ADR-083; amends ADR-003, ADR-018, ADR-020; links ADR-021, ADR-049, ADR-050, ADR-053, ADR-084, ADR-142
- **ADR-147** (runtime): amends ADR-021; links ADR-022, ADR-050, ADR-145
- **ADR-148** (styling): links ADR-085, ADR-086, ADR-120
- **ADR-149** (compiler): links ADR-040, ADR-085, ADR-120, ADR-140, ADR-148
- **ADR-150** (rendering): links ADR-001, ADR-003, ADR-009, ADR-011, ADR-049
- **ADR-151** (compiler): links ADR-035, ADR-050, ADR-090, ADR-104, ADR-139
- **ADR-152** (compiler): links ADR-035, ADR-105, ADR-139, ADR-151
- **ADR-153** (compiler): links ADR-040, ADR-056, ADR-066, ADR-104, ADR-124
- **ADR-154** (app-framework): links ADR-030, ADR-067, ADR-108, ADR-115
- **ADR-155** (components): amends ADR-109; links ADR-064, ADR-131, ADR-154
- **ADR-156** (components): links ADR-029, ADR-109, ADR-115, ADR-155
- **ADR-157** (compiler): amends ADR-115, ADR-124; links ADR-075, ADR-156
- **ADR-158** (app-framework): links ADR-052, ADR-075, ADR-108
- **ADR-159** (app-framework): links ADR-078, ADR-157, ADR-158
- **ADR-160** (components): links ADR-064, ADR-154
- **ADR-161** (components): links ADR-109, ADR-155, ADR-160
<!-- generated:adr-graph:end -->

## Adding an ADR

1. Use the next number after the highest ADR in the index and a slug:
   `ADR-NNN-short-title.md`. An ADR that would exceed the 600-line hard limit is a folder
   `ADR-NNN-short-title/` whose `README.md` carries the title, metadata block and `## Parts` table,
   with the section bodies in linked `*.md` parts (see [ADR-050](ADR-050/README.md)).
2. Write the metadata block (`Status`, `Date`, `Area`, `Issues`, optional `Supersedes`,
   `Superseded-by`, `Amends`, `Evidence`), then Context, Decision, Consequences, Alternatives.
3. Regenerate the index, graph and area registers:
   `python3 -B scripts/gen_adr_index.py --write`. If the ADR adds or changes an `Area`, its
   register must exist at `decisions/registers/<area>.md` with the generated decision block.
4. If the ADR supersedes another, update the old ADR's `Status`, `Superseded-by` and `Evidence`
   (a partial change uses `Amends` on the new ADR instead) so the link is two-sided.
5. Run `python3 -B scripts/check_decisions.py` and `python3 -B scripts/check_docs.py`.
