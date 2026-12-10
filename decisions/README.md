# Architecture Decision Records

Decisions are append-only. Superseding an ADR means writing a new one and marking the old one
`Superseded by ADR-XXX` (XXX is the number of the replacing ADR); do not rewrite history.

Status legend: **Accepted** (in force), **Proposed** (direction chosen, spike pending),
**Superseded** (replaced by a later ADR).
**Accepted (deferred)** means the decision is in force but the work is out of V1; example: [ADR-010](ADR-010-macos-via-moltenvk-deferred.md) (macOS through MoltenVK).
V1 is the first release. A feature is in V1 unless the ADR or spec that owns it says otherwise; see the [glossary](../docs/reference/glossary.md) entry V1 for the full definition.

| ADR | Title | Status |
|---|---|---|
| [ADR-001](ADR-001-vulkan-1-3-baseline.md) | Vulkan 1.3 as the native rendering baseline | Accepted |
| [ADR-002](ADR-002-webgpu-dawn-for-wasm.md) | WebGPU (Dawn) for design-time Wasm (WebAssembly), separate from Vulkan | Accepted |
| [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) | Thin RHI (render hardware interface) plus a batched 2D renderer | Accepted |
| [ADR-004](ADR-004-buy-vector-path-rasterization.md) | Buy vector path rasterization (ThorVG or Skia Graphite) | Accepted (backend spike pending) |
| [ADR-005](ADR-005-yoga-layout-adapter.md) | Yoga for Flexbox, with a small Grid subset | Accepted |
| [ADR-006](ADR-006-text-stack.md) | Text stack: FreeType, HarfBuzz, SheenBidi, ICU (International Components for Unicode) | Accepted |
| [ADR-007](ADR-007-compiler-ir.md) | A neutral IR (intermediate representation) between JSX and C++ codegen | Accepted |
| [ADR-008](ADR-008-protected-regions-and-manifest.md) | Protected regions, binding manifest, idempotent merging (superseded; markers and merger removed) | Superseded by ADR-040 |
| [ADR-009](ADR-009-deterministic-headless-golden-tests.md) | Deterministic headless [golden](../docs/reference/glossary.md) tests on a software path | Accepted |
| [ADR-010](ADR-010-macos-via-moltenvk-deferred.md) | macOS through MoltenVK, deferred from V1 | Accepted (deferred) |
| [ADR-011](ADR-011-shader-authoring-and-cross-compilation.md) | Shader authoring and cross-compilation | Proposed |
| [ADR-012](ADR-012-static-linking.md) | Static linking as a hard requirement | Accepted |
| [ADR-013](ADR-013-project-license-mit.md) | Project license is MIT | Accepted |
| [ADR-014](ADR-014-project-config-format.md) | Project configuration is versioned `tessera.json` plus a C++ API | Accepted |
| [ADR-015](ADR-015-code-style-build-cache.md) | Code style and build-cache-friendly translation units | Accepted |
| [ADR-016](ADR-016-stylesheet-engine.md) | Stylesheet engine: full CSS syntax with staged semantics | Proposed |
| [ADR-017](ADR-017-input-and-fixed-step-runtime.md) | Input handler and fixed-step runtime loop | Proposed |
| [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) | Dirty rendering, [frame pacing](../docs/reference/glossary.md), and display refresh | Proposed |
| [ADR-019](ADR-019-power-aware-runtime.md) | Power-aware runtime defaults; no full-load game loop | Proposed |
| [ADR-020](ADR-020-window-resize-and-lifecycle.md) | Window resize, DPI (dots per inch, the display scale), and lifecycle separation | Proposed |
| [ADR-021](ADR-021-async-runtime.md) | Async/await runtime; never block the UI thread | Proposed |
| [ADR-022](ADR-022-diagnostics-and-profiling.md) | Structured diagnostics, tracing, and profiling | Proposed |
| [ADR-023](ADR-023-os-event-normalization-and-foldables.md) | OS event normalization and foldable metrics | Accepted |
| [ADR-024](ADR-024-native-first-boundaries.md) | Native-first boundaries; no production bridges | Accepted |
| [ADR-025](ADR-025-error-boundaries.md) | Error boundaries and exception isolation | Accepted |
| [ADR-026](ADR-026-deep-links-and-external-activation.md) | Deep links and external activation | Accepted |
| [ADR-027](ADR-027-agent-automation-and-audits.md) | Numeric IDs, headless harness, Lighthouse-style audits | Accepted |
| [ADR-028](ADR-028-custom-native-elements.md) | Custom native elements, low-level rendering, element input | Accepted |
| [ADR-029](ADR-029-interaction-completeness.md) | Text editing, scrolling/gestures, overlays, forms | Accepted |
| [ADR-030](ADR-030-app-platform-completeness.md) | Navigation, restore, shell, i18n (internationalization), accessibility, async data | Accepted |
| [ADR-031](ADR-031-production-tooling-and-distribution.md) | Devtools, updates/signing, crash reporting | Accepted |
| [ADR-032](ADR-032-bundled-component-library.md) | Bundled component library and design tokens | Accepted |
| [ADR-033](ADR-033-app-completeness-gap-resolutions.md) | App-completeness gap resolutions/deferrals | Accepted |
| [ADR-034](ADR-034-interaction-and-overscroll-animation.md) | Interaction animation and overscroll stretch/spring-back | Accepted |
| [ADR-035](ADR-035-view-transitions.md) | View transitions: global UI effects (theme circle reveal, glitch) | Accepted |
| [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md) | Own JSX/TSX front end; React-like (not React-identical) model; built-in hooks; live view | Accepted |
| [ADR-037](ADR-037-self-contained-wasm-designer.md) | Self-contained Wasm designer engine (front end + evaluator), picker, style editing | Accepted |
| [ADR-038](ADR-038-cpp23-baseline.md) | C++23 language baseline (supersedes item 1 of ADR-015) | Accepted |
| [ADR-039](ADR-039-lowercase-html-tags-accepted.md) | Lowercase HTML tags accepted as aliases of intrinsics (reverses a subset-spec rule). Decisions 3 and 4 amended by ADR-059 | Accepted (amended by [ADR-059](ADR-059-html-tags-supported-not-rejected.md)) |
| [ADR-040](ADR-040-generated-base-and-developer-class.md) | Generated base class plus developer-owned class instead of protected regions (supersedes ADR-008); the only codegen path since #219 | Accepted (migration complete 2026-11-15) |
| [ADR-041](ADR-041-layout-observation.md) | Layout observation (`onSizeChange`), a layout read model, and container queries second | Accepted |
| [ADR-042](ADR-042-jsx-startup-surface.md) | Declarative JSX startup surface: `App` root, built-in `Startup.*`/`Resources.*` member tags, framework loading screen | Proposed |
| [ADR-043](ADR-043-launch-modes-and-state-reuse.md) | Launch modes (cold/warm/hot resume/process restore) and state reuse, activation precedence, snapshot trust | Proposed |
| [ADR-044](ADR-044-system-window-chrome-in-v1.md) | Window chrome policy in V1: system chrome by default, Windows opt-in `WindowChrome` title bar, framework-owned `AppBar`, reserved chrome tokens | Accepted (revised) |
| [ADR-045](ADR-045-browser-hosted-studio.md) | Browser-hosted designer studio on GitHub Pages (page as host, HTML shell, data-driven skins) and a stdio MCP adapter of the same engine | Accepted |
| [ADR-046](ADR-046-web-target-for-demos.md) | Web (Wasm + WebGPU) as a secondary target for running apps in the browser (amends ADR-024 and ADR-002) | Accepted |
| [ADR-047](ADR-047-component-library-layers-and-design-language.md) | Component library layers, theme versioning, "Instrument" design language, catalog and stages (amends ADR-032) | Accepted |
| [ADR-048](ADR-048-precompiled-embedded-stylesheets.md) | Precompiled stylesheets embedded as versioned blobs (prepare/resolve split), import-graph cascade order, library CSS in `@layer` | Accepted |
| [ADR-049](ADR-049-backend-extensibility.md) | Backend extensibility: RHI versioning, `shader_id` and shader sources for non-Vulkan backends, conformance suite, support tiers, community backends (amends ADR-011) | Accepted |
| [ADR-050](ADR-050/README.md) | Application-framework layer above the UI runtime: app lifecycle, services with compile-time ids resolved once at mount (no RTTI), TSX `useService<Interface>()`, task scopes, timers, observable app state, native render surfaces via typed refs (a folder of ten parts; the former `ADR-050-opt-in-app-framework-layer.md` reached the 600-line limit) | Accepted |
| [ADR-051](ADR-051-ir-record-types-and-record-values.md) | IR record types and record values: an optional module type table and a `record` expression, additive to IR v1; unblocks object-literal prop defaults (#158). Accepted (2026-11-13, owner); slices 3-4 landed, with a per-module `<module>_types.hpp` replacing the "first using component" placement (2026-11-15) |
| [ADR-052](ADR-052-networking-platform-stacks.md) | Networking: platform HTTP stacks (WinHTTP, NSURLSession, `fetch`, libcurl on Linux only) behind one `fetch`-shaped interface with a contract suite; WebSocket after V1. Accepted (2026-11-13, owner) |
| [ADR-053](ADR-053-native-metal-backend.md) | Native Metal backend for macOS and iOS (MSL through the ADR-049 shader path, Tier 2 first); supersedes ADR-010 items 2, 3 and 5. Accepted (2026-11-13, owner) |
| [ADR-054](ADR-054-studio-front-end-react-vite.md) | Studio front end is a React 19 + Vite application over the static Wasm host page; chrome only, design-time mock services are host TypeScript modules (amends the page-stack wording of ADR-045, which is not superseded). Accepted (2026-11-16, owner) |
| [ADR-055](ADR-055-studio-mock-services.md) | Design-time mock services are `*.mock.ts` project files compiled and run in a sandboxed studio worker; the engine never executes TypeScript; narrows ADR-045 decision 7 for mock files only. Accepted (2026-11-16, owner chose option B); implementation gated on the service seam |
| [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) | Generated components re-evaluate only bindings whose compile-time dependency bits are dirty, and a parent schedules a child's ticket on a prop change instead of calling its `update()`; answers the #440 fan-out measurement. Accepted (2026-11-17); slices #441, #442, #443 |
| [ADR-057](ADR-057-vector-paths-thorvg-default-and-exit.md) | `TESSERA_ENABLE_THORVG` defaults ON (the Linux lane already proves it; the Windows lane pins it OFF for its build budget), and ThorVG is replaced by an in-house rasterizer behind the unchanged `PathRasterizer` seam when a measured trigger fires. Amends ADR-004 decision 1. Accepted (2026-11-18, owner) |
| [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) | Porting a React + Vite project: every dependency and construct falls in one of four classes (source-compatible, same-API native shim package, build-time translation, not ported with a named replacement); a `port-check` tool reports the class; a typing budget says what a port edits (declarations) and what the compiler absorbs (`interface`, `enum`, `?.`, `??`, `number` inference); no npm source is ever compiled. Proposed (2026-11-19); five questions for the owner |
| [ADR-059](ADR-059-html-tags-supported-not-rejected.md) | HTML tags get one of four statuses (mapped, approximated with a warning, planned with an issue, rejected only where a web engine or JS runtime is needed) instead of being rejected; carriers stay `View`/`Text` with meaning in role, a reserved class and props; an opt-in `ui.htmlDefaults: "browser"` user-agent stylesheet resolves Q12; capability groups A-F are the roadmap. Amends ADR-039 decisions 3 and 4. Accepted (2026-11-19, owner): browser defaults on by default, full table layout, both link forms, `approximated` is a warning (error under `ui.strict`) |
| [ADR-060](ADR-060-studio-services-in-web-workers.md) | Studio services (viewer, analysis/language, format, mock) are Wasm modules in Web Workers behind one UI-agnostic, versioned, cancellable message protocol, so the V1 Tessera-built studio reuses them; parallelism is several workers, not pthreads (no SharedArrayBuffer on the static host); one C++ analysis library for the worker, CLI and MCP; Chromium only for now. Accepted (2026-11-19, owner): C++ front end in Wasm, the analysis pool built from the start, non-Chromium browsers get the read-only viewer |
| [ADR-061](ADR-061-compiler-owned-formatter.md) | The compiler owns formatting: one canonical printer (`tessera fmt`) for `.tsx`, `.css` and `tessera.json`, idempotent, meaning-preserving, never drops a comment, returns a minimal edit list; not Prettier. Accepted (2026-11-19, owner): the proposed style, format-on-save on by default, an unplaceable comment refuses the file |
| [ADR-062](ADR-062-studio-dock-library-flexlayout-react.md) | The studio dock is flexlayout-react 0.11.2 (exact-pinned) behind our own canonical layout JSON, operations and a thin adapter; no floating windows in V1; proven in a real browser with a real WebGPU canvas. Accepted (2026-11-19) |
| [ADR-063](ADR-063-browser-matching-user-agent-defaults.md) | Default styles reproduce the browser's look as far as possible, exceptions named (supersedes react-compat decision 12 and the UA-parity non-goal): one shared user-agent sheet (`ua_stylesheet_text()`) in every cascade (app host and preview) at `Origin::UserAgent`, below author/theme/inline; grows one tested rule at a time, first rule centres a bare `Button`'s label (#602); samples ship real author CSS to show the full stack. Accepted (2026-11-20, owner) |
| [ADR-064](ADR-064-astryx-style-component-system.md) | First-party UI library follows Astryx's system design (catalogue, anatomy, role-token theme model, behavior hooks, plugin tables with caller-owned server data); Instrument becomes a demo theme (amends ADR-047 item 5) | Proposed (item 6 Accepted 2026-11-26) |
| [ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md) | Custom hooks are accepted in V1 by compile-time inlining at each call site (amends ADR-036 item 3; answers ADR-058 question 3 for custom hooks) | Proposed |
| [ADR-066](ADR-066-react-core-additions-for-v1.md) | React core additions for V1: arrow components, `import React`, `memo`, `useId`, `useMemo`/`useCallback`, `??`/`?.`, handler control flow, list and string expressions, limited `useReducer` and static `useContext` (amends ADR-036) | Proposed |
| [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md) | Pending UI: `useResource`, `Suspense` as a static boundary, `useTransition`, `useDeferredValue`, `lazy` as identity, on the data store's resource model | Accepted |
| [ADR-068](ADR-068-clip-state-in-a-storage-buffer.md) | Clip state in a per-frame storage buffer: RHI 1.12 `bind_storage_buffer`, clip records for rounded rect, ellipse and polygon, `CpuCanvas` shaped-clip reference, for `clip-path` (#615) | Accepted |
| [ADR-069](ADR-069-awaitable-declares-no-resume.md) | An awaitable declares when its frame will never resume: `declare_no_resume` drops the continuation reference so an abandoned task pair is freed at its owner instead of leaking (#770) | Accepted |
| [ADR-070](ADR-070-frame-arena-not-pmr.md) | A custom frame arena, not `std::pmr`: one block with an explicit reset, a high-water counter and a fixed capacity that fails with a diagnostic; closes memory-model-v1 open question 1 (#701) | Accepted |
| [ADR-071](ADR-071-gpu-compute-tile-rasterizer.md) | A GPU compute tile rasterizer (Vello-style) for vector paths, amending ADR-057/ADR-004: cost scales with segments, not pixels; encode stays CPU-incremental, flatten/stroke/morph on the GPU; spike evidence recorded (#683) | Accepted with conditions (2026-11-26) |
| [ADR-072](ADR-072-rhi-copy-buffer-to-texture.md) | RHI 1.17: copy a buffer into a texture inside a command list (the handoff from the compute rasterizer to the renderer), one command and one capability; alternatives include a resolve pass that needs no RHI change (#683) | Accepted (slices 1-2; WebGPU/Metal proposed) |
| [ADR-073](ADR-073-window-presets-in-project-config.md) | Window presets declared in `tessera.json` (`window.presets`, `window.preset`, min/max window bounds): named sizes the Studio, headless runs (`--window-preset`, `all`) and the first native window share, with a simulated fold posture and hinge angle (no CSS angle: W3C has none); data only, bundled skins only, no runtime switching | Proposed |
| [ADR-081](ADR-081-declarative-overlay-element.md) | Overlays open from TSX through a declarative `<Overlay>` element (children are the component's own subtree) anchored by a `ref`; `OverlayBinding` is the engine side (#1048, #1059) | Accepted |
| [ADR-074](ADR-074-stylesheet-environment-w3c-names-and-tessera-prefix.md) | Stylesheet environment: the standard fold media features (`device-posture`, `*-viewport-segments`), `env()` with the standard variables, and `--tessera-` author-defined variables (hinge angle, IME and gesture insets) where the W3C has none; the angle is continuous and paint-only, never in the media context | Proposed |
| [ADR-075](ADR-075-fetch-shim-and-query-layer.md) | Server data in TSX: a `fetch` shim (chain form, typed `json()`, abort via effect cleanup) and a `tessera/query` layer (`useQuery`, `useMutation`, `QueryClient`) over one abstract `HttpService` whose default is `NetClient` and the existing data store, with a coverage table | Proposed |
| [ADR-077](ADR-077-tessera-cli-design-time.md) | One `tessera` command for design time: verbs over the existing drivers, a native `watch` loop with the devtools hot-reload rules, optional windowed preview, MCP gaps closed through the verbs, no second engine | Proposed |
| [ADR-078](ADR-078-secret-storage-platform-keystore.md) | Secret storage: an async `SecretStore` over a blocking per-platform keystore seam (Credential Manager, Secret Service over the in-tree D-Bus code with no libsecret, Keychain, Android Keystore), no insecure fallback, Wasm reports unavailable, secrets never reach logs, a named in-memory fake; threat model excludes same-user malware (#841) | Proposed |
| [ADR-079](ADR-079-html-table-layout-engine.md) | HTML tables as a carrier (`View` with injected roles and `display: table*` from the user-agent sheet) laid out by a `TableEngine` behind the grid seam; spans via `aria-colspan`/`aria-rowspan` on `LayoutInput`; collapsed borders overlap; no new node kind (#543, ADR-059 group D) | Accepted |
| [ADR-080](ADR-080-conditional-instance-keeps-state.md) | A conditional component instance keeps its state across toggles (keep-alive branch slots, elements and instances alike); `key` resets; destroy-on-false listed as the owner-gated alternative (#283) | Proposed |
| [ADR-076](ADR-076-per-fragment-gradients.md) | Per-fragment gradients: one quad per gradient layer, stops in the frame storage buffer, RHI 1.20 capability with a banded fallback, premultiplied interpolation (#617) | Accepted |
| [ADR-082](ADR-082-add-on-packages-and-extension-api.md) | Add-ons: packages that carry contributions (elements, services, shaders, styles, assets), a versioned source-level Extension API with conformance, and a measured runtime-sandbox spike; no plugin ABI | Accepted (tier 3: spike) |
| [ADR-084](ADR-084-native-d3d12-backend.md) | Native Direct3D 12 backend for Windows (RHI 1.26; DXIL through the ADR-049 shader path; Tier 3, opt-in, Vulkan stays default). Accepted (2026-12-03, owner) |
| [ADR-083](ADR-083-persistent-frame-target.md) | A window keeps one persistent frame target: partial frames paint into it and copy only the damage into the swapchain (per-image age), full redraws paint directly; adaptive scale/glass/MSAA on one path; gated on a measured GPU-time and power comparison (#1270) | Proposed |
| [ADR-091](ADR-091-in-app-drag-and-drop.md) | In-app drag and drop is Tessera-native (pointer capture, gesture arena, drag layer on the overlay layer, keyboard path required); OS drag only for external files, text and cross-window drags; one payload type for both (#1324) | Accepted |
| [ADR-092](ADR-092-structured-image-sources.md) | Structured image sources for `<picture>`: `Image.sources` is a fixed built-in array-of-groups IR shape (not a declared record), lowered to one `ResponseSources` with per-group priority and `sizes` (#1299) | Proposed |
| [ADR-093](ADR-093-developer-authored-native-subtree.md) | A developer-authored native subtree stands in for a component of known anatomy as a custom element that declares its parts (part proxies for `::part()`, a11y and automation; no logical/physical split); options A (logical elements over one physical node) and C (author-asserted fusion) deferred on the #1298 slice 0 measurement; part geometry is pushed as a framework-owned table; needs the ADR-028 runtime half first (#1393) | Accepted |
| [ADR-094](ADR-094-fluent-cpp-view-builder.md) | A header-only fluent C++ builder (`ui::build::El`) over the public `Node` setters for authoring a static scene without TSX; no second render path or component model; codegen unchanged; prototype in `node_builder.hpp` (Proposed, compiler work first) | Proposed |
| [ADR-095](ADR-095-park-removed-list-rows.md) | A generated keyed list parks the rows it removes (bounded to max(512, peak live rows) and 256 passes, unmounted, state kept) and revives them when the key returns; filter -31% to -36%, search up to -61% UI-thread CPU on guibench (#1450) | Accepted |
| [ADR-096](ADR-096-yoga-maintained-fork.md) | Yoga is a maintained in-tree fork of v3.2.2 (`8e31207cf5d5`): eleven patches, +563/-46 lines over 15 files; identity and license in `third_party/yoga/UPSTREAM.md`, patches in `PATCHES.md`, upstream taken by choice with a sync log; directory move left open | Proposed |
| [ADR-097](ADR-097-compiler-analysis-and-pass-pipeline.md) | A named analysis and pass pipeline between IR validation and codegen: ordered passes with one contract, cached analyses, remarks that explain what was and was not optimized, a `compiler.passes` switch per pass; `decide_windowing` is the first pass; the list-filter-visibility rewrite is the pilot (slices 0 and 1 implemented) | Proposed |
| [ADR-104](ADR-104-timers-and-async-in-effects.md) | Timers in `useEffect` (`setTimeout`/`setInterval`/`clearTimeout` on a same-effect handle) as additive `startTimer`/`clearTimer` actions owned by the effect, armed through the `TimerHost` service on the injected clock and the loop's `TimerQueue`, interval clamp, cancelled on cleanup/deps/unmount; async effects (`useAsyncEffect`, `await sleep(ms)`) lowered to coroutines under the `AsyncEffectHost` over a `TaskScope` (service-call awaits, `catch` and result binding designed, not yet implemented) | Accepted |
| [ADR-100](ADR-100-compiler-gaps-from-wave-c.md) | Wave C compiler gaps closed, additive IR: `includes`/`endsWith` string methods, `e.stopPropagation()` as one `stopPropagation` action (adapter ends the dispatch), expression-valued `<Overlay>` `side`/`align`/`gap`/dismiss flags/`persistent`, `aria-haspopup` and `State::HasPopup` |
| [ADR-099](ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md) | A glTF 2.0 3D viewer (static meshes, PBR-lite, orbit camera) composed as a render-to-texture node; cgltf vendored as the loader; an additive RHI 1.27 (depth attachment, depth/cull state, indexed draw, 3D capability) with null-backend semantics and lavapipe goldens | Proposed |
| [ADR-098](ADR-098-image-load-events.md) | `Image onLoad`/`onError`: the paint sink reports the load outcome through a per-node `ImageLoadTracker`; the generated component records the report and dispatches the handler from the top of `flush_update()` (never inside paint), one call per resolved selection; `irVersion` stays 1 (#1358) | Proposed |
| [ADR-090](ADR-090-no-imperative-animation-apis.md) | No imperative browser timing or animation API: `requestAnimationFrame`, timer-driven animation, the Web Animations API and per-frame app hooks are rejected with a diagnostic naming the declarative replacement (CSS transition/keyframes, `useAnimatedValue`, `startViewTransition`, custom native element for per-frame drawing); `useReducedMotion()` is a V1 hook (#1315, #1316) | Accepted |
| [ADR-105](ADR-105-router-guards-and-query.md) | Router guards, query and Navigate: a blocker flag on `NavController` (held push/replace/pop_to/back, `proceed`/`reset_block`, `RouteSnapshot::blocked`), an unload guard as a lifecycle terminate vote, the query on the `NavEntry` (`set_query` in place, bounded), and `useBlocker`/`useSearchParams`/`<Navigate>` lowering to `RouterService` calls, keyed observables and a navigate-on-mount component | Accepted |
| [ADR-108](ADR-108-typed-data-layer-runtime.md) | The typed data layer (runtime half of ADR-075, #1525): `QueryClient` (typed list/nullable/record data, stale time, refetch interval, keyed invalidation), `Mutation` (pending/error/onSuccess, declared invalidation, double-submit dedupe) and `InterceptedHttpService` (request interceptors, single-flight 401 refresh) over `HttpService` and `DataStore`; scope mandatory; TSX slices remain |
| [ADR-109](ADR-109-data-grid.md) | A data grid built from controlled TSX parts (frame, header, head cell, row, cell; the row Children are the cell template, rows keyed by an int `rowId`, VirtualList body supplied by the caller) plus plain C++ models (paging, sort cycle, selection by stable id, column sizing, row cursor) over the existing table roles; six new `aria-*` schema props; no `DataGrid<T>`, no `Role::Grid` yet | Accepted |
| [ADR-101](ADR-101-raster-map-component.md) | A raster Map component: Web-Mercator XYZ tiles at fractional zoom behind a `TileSource` + user-supplied fetcher seam (no bundled tiles, no network in the engine, attribution required); async loader on the runtime completion queue; byte-budgeted LRU cache with parent-tile fallback; frame plus surface box in TSX, markers and source in C++; idle presents nothing | Accepted |
| [ADR-103](ADR-103-record-typed-component-props.md) | Record-typed component props: an object literal, a nested record or an array of records on a component reference lowers against the callee's declared prop type (project-wide prop table, caller's names resolve the fields), validated closed and required, written once or compared with the generated `operator==` and per-leaf dirty bits; first consumer `Chart` `options`/`series`/`type` and `chart_spec_from_records`; additive IR, `irVersion` stays 1 |
| [ADR-106](ADR-106-i18n-shim-namespaces-typed-keys-defaults.md) | The i18n shim gains namespaces (`ns:key` = dotted id, `useTranslation("ns")`), literal-union typed keys expanding to one message per literal, build-time default values, supported/rejected i18next options and an i18next JSON catalog import | Proposed |
| [ADR-110](ADR-110-dom-browser-api-substitutes.md) | Typed substitutes for DOM/browser APIs: `TESSERA_JSX_SUBSET_DOM` names the replacement (`useWindowEvent`, `useShortcut`, `useElementSize`/`useIntersection`, `useStorage`, `useDocumentTitle`, `useClipboard`, ref ops), listeners are component-scoped, `useShortcut` is sugar for `useHotkeys`; slice 1 implemented, six substitutes staged | Proposed |
| [ADR-114](ADR-114-live-hub-tsx-surface.md) | The TSX surface of the live connection: built-in `LiveHub` service (status, connected, failures, error, keyed topic and count cells; connect, disconnect, publish, invalidate_on) with no new hook or IR, `LiveTypedTopic<T>` for typed messages, `LiveCodec::publish`, `FakeLiveHub`; ADR-113 follow-ups (`sx-classify --project`, STYLE_DYNAMIC fix-it, palette tokens mapped to the bundled themes) | Proposed |
| [ADR-113](ADR-113-dynamic-style-values-via-custom-properties.md) | Dynamic style values reach the stylesheet only through inline CSS custom properties (`style={{"--w": width}}` read by `var(--w)`), riding the existing style dirty domain; generated member names for custom properties are injective; `tessera sx-classify` turns an `sx` object into a class, a `style` attribute and theme tokens | Accepted |
| [ADR-116](ADR-116-router-i18n-completions.md) | Router and i18n completions (#1528-#1530): keyed blocker holds (`set_block`, any condition expression, the router service as the unload guard), typed and defaulted `useSearchParams` with `has` and multi-key set, typed `useParams`, template/`const` keys with `context` and `ordinal` in `t()`, ICU formats on i18next import, and the `--import-i18next`, `--extract-catalog`, `--check-translations` CLI commands | Proposed |
| [ADR-115](ADR-115-use-mutation.md) | `useMutation(api.method, { onSuccess, onError, invalidates })` (#1525): pending/failed/error are generated state cells, `save.mutate(...)` is a `mutate` action, `mutations[]` in the IR, a `MutationProvider` service seam with `ui::pending::MutationCell` and `appfw::MutationPort` over `QueryClient`; `useQuery`, optimistic updates and the `fetch` chain staged | Proposed |
| [ADR-111](ADR-111-handler-language-gaps.md) | Handler and state language gaps for real-app ports (#1533): block-body `useMemo` folded into one expression (landed), `number` fix-it hints by name (landed), handler `for...of` (`forEach` action), array spread (`listConcat`), `Set<T>` as a unique list (`unique`, `has`) and list `includes` landed; `Record`/`Map` keyed collections specified, not built |
| [ADR-120](ADR-120-build-time-names-and-style-tables.md) | Production style data is constexpr typed tables (the blob is design-time/hot-reload only); build-time names are content-hash static symbols shared by tables and generated code (static `className` is a `ClassList` constant, zero allocation); animation controls take symbols and the event queue never drops end/cancel; literal `querySelector`/`getElementById`/`closest` resolve to a ref at compile time inside the component; StyleId/variants Planned | Accepted |
| [ADR-121](ADR-121-lazy-is-lazy-init.md) | `lazy(() => import(...))` means lazy initialization, never code loading: a `lazy` route or conditional component is built on first show as a commitment, a named diagnostic replaces the silent eager build when it cannot be, optional idle hint, per-route data follows the route, `<img loading="lazy">` loads on first viewport entry (#1563) |
| [ADR-123](ADR-123-interaction-cost-independent-of-off-screen-rows.md) | Scroll stepping visits a thread-local registry of scroll containers, hover and hit test do not search every node (id search only after a scene change, wide-parent index for hits), the scheduler keeps per-hook lists with O(1) detach, and the content-visibility walk uses the wide parent index on an exact restyle scope and a quiet journal; hover, menu, compare and idle stop depending on the row count, scroll slope -85% (guibench 1000 to 3000 rows) | Accepted |
| [ADR-122](ADR-122-generative-ui-sandbox.md) | Generative UI: a `GenUi` component with a sandbox object evaluates model-written TSX (not a JSON spec, no C++ compile) through the existing parse, lower and evaluator pipeline; subset rules plus limits, component allow list, `onAction` callback, keyed streaming reconcile; services later as a capability broker over IR `callService`; spike first (proposed, #1566) |
| [ADR-124](ADR-124-promise-style-handler-apis.md) | Promise-style handler APIs (`.then`/`.catch`/`.finally`, handler `try/catch`, `await` and `async` handlers, `Promise.all/race/allSettled`, optional chaining) are accepted through one lifetime model: a handler task owned by a per-site slot in the component's `TaskScope`, latest wins, cancelled on unmount, weak component reference, continuations at a frame boundary, typed error value with a compile-time error route (`TESSERA_JSX_ASYNC_UNHANDLED`), bounded depth and queues, parked rows cancel; `new Promise`, thenables, generators, stray `setTimeout`, top-level `await` stay rejected; genui sandbox shares the rules (#1571) | Proposed |
| [ADR-125](ADR-125-born-parked-rows.md) | A `content-visibility: auto` row that was never laid out is parked before it is styled (first frame, rebuilt style tree), so the first layout builds the row shells only (3 000 rows: Yoga peak 48 904 to 6 703 nodes, 241 to 183 MiB resident); shells take intrinsic, fixed, learned or 32 px sizes; a wake above the viewport anchors the scroll offset; `scrollIntoView` below a parked row reveals the row | Implemented, owner review of two choices pending |
| [ADR-126](ADR-126-stage-3d-scene-component.md) | Stage: a general tiered 3D scene component (a box in the 2D layout with an off-screen target) with a declarative three.js-style TSX API (elements, props, a clock signal and bounded frame expressions instead of callbacks), additive IR kinds `Stage`/`Stage3D`, one scene runtime for compiled and evaluated code, Tier 0 (poster or CPU projection) to Tier 3 chosen by ADR-119 capabilities, shared budgeted resources, generative UI budgets, Viewer3D kept separate, RHI built on ADR-099's 1.27 (owner decisions recorded 2026-12-10; data and simulation layer after V1, #1586) | Proposed |
| [ADR-127](ADR-127-safety-profile.md) | Tessera safety profile, an adaptation of NASA/JPL's Power of Ten: rules 1 and 2 (no unbounded recursion or loop) enforced on every path that touches untrusted input (named cap, named error, pathological-input test), rule 7 enforced by a `[[nodiscard]]` gate on `std::expected` APIs, rule 10 by `-Werror` plus the nightly clang lane, rule 4 a ratcheted `readability-function-size` warning (100 lines today, p99 is 107), rules 3 and 5 not adopted, rules 6, 8 and 9 stated as met | Proposed |
| [ADR-111](ADR-111-handler-language-gaps.md) | Handler and state language gaps for real-app ports (#1533): block-body `useMemo` folded into one expression (landed), `number` fix-it hints by name (landed), `Set<T>`/array spread/handler loops get their own diagnostics; `forEach` action, `listConcat`, list `includes` and keyed collections specified, not built |
| [ADR-119](ADR-119-platform-and-hardware-capabilities.md) | Platform and graphics backend are compile-time (HAL interface plus one `src/platform` implementation per OS, with an audit of today's violations); hardware (ISA tier, GPU class) is detect-once then runtime dispatch where portable is the byte-exact reference and `TESSERA_FORCE_PORTABLE=1` forces it; one immutable capability registry (`PlatformCaps`) with fake-caps testing seam and service requirements (`CapabilityUnmet`); per-ISA CMake options and a `minimal` preset; `tessera-variant.json` build manifest and the store/installer mapping; ADR-102 stage placement = declared priority list, first available wins | Proposed |
| [ADR-117](ADR-117-map-chart-family-surface.md) | The map chart family is a `ChartSurface` kind (`MapChartRaster`, `make_map`); geometry packs are built in and referenced by id (an invented sample pack, no real-world data bundled); TSX reuses `Chart` with `choropleth`, `bubbleMap`, `arcs`, `routes`, `series.regions`, `series.flows` and `options.geo`; layout change morphs, drilldown is a two-scene zoom transition, flow beads are the only perpetual animation | Accepted |
| [ADR-118](ADR-118-persisted-state-use-storage.md) | Persisted state: `useStorage` (raw string) and `useStorageJson` (JSON scalar) are a `useState` plus a literal key (IR `state[].persist`) over a `StateStorage` service (cache over `Storage`, async load, coalesced atomic save, cross-component notify); `r.scrollIntoView()`, `useIntersection` and `useClipboardRead` land; records/lists deferred | Proposed |
| [ADR-111](ADR-111-handler-language-gaps.md) | Handler and state language gaps for real-app ports (#1533): block-body `useMemo` folded into one expression (landed), `number` fix-it hints by name (landed), `Set<T>`/array spread/handler loops get their own diagnostics; `forEach` action, `listConcat`, list `includes` and keyed collections specified, not built |
| [ADR-112](ADR-112-live-service.md) | `LiveService` (#1535): text-framed `LiveTransport` seam (fake in-module), envelope and SignalR JSON dialects, topics and status as `Observable`s, backoff reconnect on the `TimerQueue`, polling fallback, message/resync invalidation into `QueryClient`, silence watchdog; opt-in in-memory `CookieJar` wrapper; real WebSocket back ends staged | Proposed |
| [ADR-107](ADR-107-forms-bridge-react-hook-form-zod.md) | Forms bridge: zod `z.object` subset imported as text onto the existing rule matrix (drops reported as diagnostics), `FieldArray` keyed rows, `FormSession` (dirty/submitting/reset(values)/server errors), explicit port-check rows for react-hook-form/zod; amended: the forms shim lowers `useForm`/`register`/`Controller`/`handleSubmit`/`formState`/`reset` and the zod schema onto `Form`/`Field` (class B), `SyncRule` gains `OneOf`/code/message/skip_empty, and `tessera_codegen --codemod-forms` migrates a file | Accepted |
| [ADR-089](ADR-089-structure-journal.md) | A structure journal replaces the process-wide structure epoch: a structural change patches the style tree, layout input and bridges for the parent that changed instead of rebuilding the scene; typed interned style values and fewer whole walks carried with it; gated on measured click latency at 3,000 rows (#735 follow-up) | Proposed |
| [ADR-085](ADR-085-typed-style-values.md) | Typed style values and property ids: values are parsed once at prepare, in generated code or in a setter, carried typed (8-byte entries) through the blob, cascade and computed style, and read without parsing; gated on a zero-parse steady frame and byte-identical goldens | Proposed |
| [ADR-086](ADR-086-symbols-not-strings.md) | Identifiers are symbols, not strings, in the production runtime: generated symbol tables, integer selector matching, typed aria flags, names stripped from production builds, and a string-op gate | Proposed |
| [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) | Dormant subtrees (`content-visibility`) and automatically windowed `.map` lists: the number of nodes the passes visit stops following the number that exist; kept-alive branches keep their caches so a page switch is not a rebuild; gated on 3,000-row probes at or below 8 ms with pixel-identical output | Proposed |
| [ADR-088](ADR-088-build-time-style-resolution.md) | Style resolved at build time for statically known structure: the generator classifies each rule against each template element and bakes typed style ids, pseudo-state and environment variants into the binary; the dynamic engine stays as the fallback and the design-time engine | Proposed |
| [ADR-102](ADR-102-compute-and-device-dataflow-services.md) | Device and compute apps are C++ services with bounded dataflow (service-owned threads, SPSC rings with declared drop policy, cross-thread observable publisher); frames reach the UI as handles (surface fast path, `<Image>` handle string, `<video>` source id), never as TSX values; vendor-neutral RHI interop, user-chosen compute libraries; TSX compute limited to proposed single-expression functions | Proposed |

## Dependency overview

```
ADR-001 Vulkan 1.3 ─┬─ ADR-003 RHI + 2D renderer ── ADR-004 vector paths
ADR-002 WebGPU/Dawn ─┘        │                     ADR-006 text
                              ├─ ADR-005 layout
                              ├─ ADR-009 goldens
                              └─ ADR-011 shaders

ADR-007 IR ── ADR-008 protected regions (superseded) ── ADR-040 generated base + developer class
ADR-010 macOS (deferred)
ADR-012 static linking (cross-cutting: build, licenses, accessibility)
ADR-013 MIT license (cross-cutting: dependency choices)
ADR-014 project config (cross-cutting: generator, runtime, tooling)
ADR-015 code style/build cache (cross-cutting: all C++ code)
ADR-016 stylesheet engine ── ADR-005 layout
ADR-017 input + fixed-step loop ── ADR-018 dirty rendering/frame pacing
ADR-019 power-aware defaults (cross-cutting: runtime, pacing, quality)
ADR-020 window resize/lifecycle ── ADR-017 loop, ADR-021 async
ADR-021 async/await runtime ── ADR-020 resize, ADR-022 diagnostics
ADR-022 diagnostics/profiling (cross-cutting: all subsystems)
ADR-023 OS event normalization/foldables ── ADR-020 lifecycle, ADR-017 input
ADR-024 native-first boundaries (cross-cutting: runtime, compiler, designer, mobile)
ADR-025 error boundaries (supersedes the error-boundary limit in ADR-007)
ADR-026 deep links/external activation (cross-cutting: HAL, routing, security, startup)
ADR-027 automation IDs/headless/audits (cross-cutting: compiler, UI, diagnostics, CI)
ADR-028 custom native elements (cross-cutting: JSX/IR, RHI, shaders, input, tests)
ADR-029 interaction completeness (text editing, scroll/gestures, overlays, forms)
ADR-030 app platform (navigation, restore, shell, i18n, accessibility, async data)
ADR-031 production tooling (devtools/hot reload, updates, crash reporting)
ADR-032 component library/design tokens (product layer)
ADR-033 gap resolutions (cross-cutting: text/scroll/overlay/forms/nav/restore/shell/i18n/a11y/data/production)
ADR-034 interaction/overscroll animation (visual state, platform profiles, spring-back)
ADR-041 layout observation (accepted) ── ADR-020 resize, ADR-018 dirty rendering, ADR-016 stylesheet
ADR-046 web target for demos ── ADR-002 WebGPU, ADR-024 boundaries, ADR-037 designer
ADR-047 component library layers/design language ── ADR-032 component library, ADR-016 stylesheet
ADR-048 precompiled stylesheets (accepted) ── ADR-016 stylesheet, ADR-047 component library, ADR-046 web target
ADR-050 app framework layer ── ADR-021 async, ADR-030 app platform, ADR-040 generated base, ADR-043 launch modes
ADR-051 IR record types (accepted) ── ir-v1 spec, jsx-subset-v1 8.5, ADR-040 generated base
ADR-052 networking (accepted) ── ADR-050 app framework, ADR-021 async, ADR-012 static linking
ADR-053 native Metal backend (accepted) ── ADR-010 macOS deferred (superseded in part), ADR-049 backend extensibility, ADR-003 thin RHI
ADR-054 studio front end React 19 + Vite (accepted) ── ADR-045 browser-hosted studio (page stack amended), ADR-024 boundaries (unchanged), ADR-050 section 3.1 item 6 (preview fakes)
ADR-055 studio mock services (accepted) ── ADR-054 studio stack, ADR-045 decision 7 (narrowed for mock files), ADR-050 preview fakes, services design (post-V1)
ADR-056 update dependency masks (accepted) ── ADR-040 generated base, ADR-018 dirty rendering, observable design note
ADR-057 vector paths: ThorVG default ON + measured exit (accepted) ── ADR-004 buy vector paths (decision 1 amended), ADR-012 static linking, ADR-009 goldens
ADR-058 React + Vite port compatibility classes (proposed) ── ADR-036 own front end, ADR-039 lowercase tags, ADR-024 no JS runtime, ADR-051 record types, ADR-050 app framework
ADR-059 HTML tags supported not rejected (accepted) ── ADR-039 lowercase tags (amended), ADR-058 port classes, ADR-036 closed IR kinds, ADR-024 no JS runtime
ADR-060 studio services in web workers (accepted) ── ADR-045 browser-hosted studio, ADR-054 React chrome (stepping stone), ADR-055 mock worker, ADR-024 no JS runtime, ADR-061 formatter service
ADR-061 compiler-owned formatter (accepted) ── ADR-036 own front end, ADR-060 format worker, ADR-058 ports, ADR-024 no JS runtime
ADR-062 studio dock library (accepted) ── ADR-054 React renders the canvas once, ADR-060 V1 rebuilt with Tessera, workbench layout spec
ADR-064 Astryx-style component system (proposed) ── ADR-047 component library, ADR-063 UA defaults, ADR-016 stylesheet, ADR-024 no JS runtime, ADR-034 interaction
ADR-065 custom hooks by inlining (proposed) ── ADR-036 own front end, ADR-058 React ports, ADR-064 behavior hooks, ADR-040 generated base
ADR-066 React core additions (proposed) ── ADR-036 own front end, ADR-058 React ports, ADR-065 custom hooks, ADR-051 records
ADR-067 pending UI (accepted) ── async-data-v1 resources, ADR-021 async runtime, ADR-050 services, ADR-066 React additions, error-boundaries-v1
ADR-068 clip storage buffer (accepted) ── ADR-003 thin RHI, ADR-049 RHI versioning, ADR-053 Metal, ADR-004 vector paths
ADR-069 awaitable declares no resume (accepted) ── ADR-021 async runtime, ADR-050 app framework, async design, background-work design
ADR-070 frame arena (accepted) ── memory-model-v1 sections 2/3/9, #701 measurement
ADR-071 GPU compute tile rasterizer (accepted with conditions) ── ADR-057 vector paths exit, ADR-004, ADR-068 storage buffers, ADR-049 RHI versioning
ADR-072 RHI copy buffer to texture ── ADR-071 compute rasterizer handoff, ADR-049 RHI versioning, ADR-003 thin RHI
ADR-078 secret storage (proposed) ── security.md sections 6/11, ADR-012 static linking (no libsecret), ADR-021 async runtime, ADR-050 services, ADR-052 net tokens, #403 redaction gate
ADR-080 conditional instance keeps state (proposed) ── element-transitions-v1 section 3.2, compiler-node-state section 2, ADR-036 React-like model, ADR-058 ports
ADR-082 add-ons and Extension API ── ADR-012 / ADR-024 (no plugin ABI, unchanged), ADR-049 versioning pattern, ADR-028 elements, ADR-050 services
ADR-083 persistent frame target (proposed) ── ADR-018 dirty rendering, ADR-020 window resize, ADR-003 thin RHI, ADR-049 RHI versioning, #1270
ADR-089 structure journal (proposed) ── ADR-018 dirty rendering, #735, #711, #731, #732, #701, PR #1281 (guibench)
ADR-085 typed style values (proposed) ── ADR-048 precompiled stylesheets, ADR-016 stylesheet engine, ADR-089, ADR-086, #735
ADR-086 symbols not strings (proposed) ── ADR-024 native-first, ADR-040 generated base, ADR-085, #733, #701
ADR-087 dormant subtrees and windowing (proposed) ── ADR-080 keep-alive branches, ADR-018, virtualization-v1, ADR-089, ADR-088
ADR-093 developer-authored native subtree ── ADR-028 custom elements, ADR-040 generated base, ADR-047 component library layers, ADR-086, component-parts-v1, custom-elements-v1, #1298
ADR-095 park removed list rows ── ADR-080 keep-alive, ADR-087 dormant subtrees, compiler-node-state, #1450
ADR-096 Yoga maintained fork ── ADR-005 Yoga adapter, ADR-095, ADR-087, dependencies.md, THIRD_PARTY_NOTICES
ADR-097 compiler analysis and pass pipeline (proposed) ── ADR-056 update masks, ADR-051 records, ADR-080, ADR-085, ADR-086, ADR-087, ADR-088, ADR-095, compiler.md
ADR-099 glTF 3D viewer and RHI 3D extension (proposed) ── ADR-049 RHI versioning, ADR-050 native render surfaces, ADR-028 custom elements, ADR-009 goldens, ADR-087 dormancy, viewer3d design
ADR-098 image load events (proposed) ── ADR-092 structured image sources, ADR-040 generated base, ADR-056 schedule_update, image_load.hpp, #1358
ADR-102 compute and device dataflow (proposed) ── ADR-050 services and surfaces, ADR-028, ADR-049 RHI extension, ADR-082 add-ons, ADR-024, ADR-021, media-capture-v1, compute-dataflow, frame-handles
ADR-091 in-app drag and drop ── ADR-090, ADR-018, ADR-019, ADR-087, platform-shell-v1, scroll-and-gestures-v1, interaction-defaults-v1
ADR-100 wave C compiler gaps ── ADR-066 string methods, ADR-081 overlay element, ir-v1-expr.md, scene-graph.md, react-compat.md Q3
ADR-104 timers and async in effects ── ADR-050 TaskScope and timer wake source, ADR-090 no imperative animation, ADR-021 async runtime, jsx-subset-v1-jsx.md section 12.1
ADR-094 fluent C++ view builder ── ADR-040 generated base, ADR-050 layers, ADR-056 update masks, ADR-088 build-time style
ADR-090 no imperative animation APIs ── ADR-019 power-aware runtime, ADR-024 native-first, ADR-028 custom elements, ADR-035 view transitions, ADR-041 layout observation, ADR-046 web target, ADR-058 ports
ADR-088 build-time style resolution (proposed) ── ADR-048 precompiled stylesheets, ADR-016, ADR-085, ADR-086, ADR-087
ADR-105 router guards and query ── navigation-v1 section 4, router-shim-v1, ADR-050 termination vote, ADR-058 class B shims, ADR-075
ADR-108 typed data layer (proposed) ── ADR-075 fetch shim and query layer, ADR-050 services, ADR-052 networking, ADR-067 useResource, async-data-v1, query-v1
ADR-109 data grid ── ADR-064 component system, ADR-087 windowing, ADR-100 schema aria props, ADR-075 fetch shim and query layer, virtualization-v1, Table and Pagination specs
ADR-101 raster map component ── ADR-018 dirty rendering, ADR-021 async runtime, ADR-040 generated base, ADR-052 networking, ADR-012 static linking, chart-options-api (surface box)
ADR-103 record-typed component props ── ADR-051 records, ADR-066 dynamic fields, ADR-056 dirty bits, ADR-040 generated base, chart-options-api
ADR-106 i18n shim namespaces/typed keys ── ADR-058 shim packages, i18n-v1, message-format
ADR-110 DOM/browser substitutes ── ADR-041 layout observation, ADR-064 behavior hooks, ADR-065 custom hooks, ADR-090 no imperative APIs, jsx-subset-v1-jsx.md
ADR-116 router and i18n completions ── ADR-105, ADR-106, ADR-050 termination vote, ADR-058 class B shims, router-shim-v1, store-i18n-shims-v1
ADR-111 handler language gaps ── ADR-066 handler control flow and record spread, ADR-051 additive IR, ADR-100 string methods, subset spec 8-9
ADR-119 platform and hardware capabilities ── ADR-019 power, ADR-020 HAL, ADR-049 shader cross, ADR-050 services/TestApp, ADR-102 stage placement, platform-caps-v1, updates-and-distribution-v1
ADR-112 live service ── ADR-052 networking, ADR-108 typed data layer, ADR-104 timers, ADR-050 Observable, live-v1
ADR-114 live hub TSX surface ── ADR-112 live service, ADR-050 useService/useObservable, ADR-108 QueryClient, ADR-113 dynamic style, ADR-064 theme tokens
ADR-118 persisted state ── ADR-110 DOM substitutes, ADR-050 services, ADR-104 implicit service precedent, ADR-041 layout observation, dom-substitutes-v1.md
ADR-113 dynamic style via custom properties ── ADR-016 stylesheet engine, ADR-056 dirty masks, ADR-085 typed style values, ADR-064 theme tokens, subset spec 10.3
ADR-115 useMutation ── ADR-075 fetch shim and query layer, ADR-108 typed data layer, ADR-067 useResource, ADR-050 services, ADR-104 inline callbacks, query-v1 section 3
ADR-117 map chart family surface ── ADR-101 raster map, ADR-103 record-typed props, ADR-018 dirty rendering and frame pacing
ADR-120 build-time names and style tables ── ADR-048 blob, ADR-085 typed values, ADR-086 symbols, ADR-088 build-time resolution, ADR-110 DOM substitutes
ADR-121 lazy is lazy init ── ADR-067 lazy identity, ADR-087 dormant subtrees and mount, ADR-080 conditional keeps state, ADR-120 style tables, router-shim-v1
ADR-123 interaction cost independent of off-screen rows ── ADR-087 dormant subtrees, ADR-089 journal, ADR-095, ADR-096 Yoga fork, perf-scale-with-rows
ADR-122 generative UI sandbox ── ADR-040 generated base, ADR-050 services, ADR-110 DOM substitutes, ADR-121 lazy init, compiler-wasm section 7, ir-v1, jsx-subset-v1
ADR-124 promise-style handler APIs ── ADR-075 fetch chain, ADR-104 async effects, ADR-111 handler gaps, ADR-021 async runtime, ADR-108 epochs, ADR-087 parked, ADR-122 genui
ADR-125 born-parked rows ── ADR-087 dormant subtrees (amends slice 1), ADR-095, ADR-121, ADR-123, ADR-096 Yoga fork, node-footprint, born-parked-rows
ADR-126 Stage 3D scene component ── ADR-099 Viewer3D and RHI 3D extension, ADR-119 capabilities, ADR-087 dormancy, ADR-083 frame target, ADR-090 timing APIs, ADR-122 genui, ADR-124, ADR-040, stage design folder
ADR-127 safety profile ── ADR-015 code style, ADR-022 diagnostics, ADR-038 C++23, ADR-070 frame arena, ADR-122 genui, security, sanitizers lane
ADR-107 forms bridge ── ADR-029 interaction completeness, ADR-058 port tiers, ADR-075 fetch shim, forms-and-validation-v1 section 10
ADR-076 per-fragment gradients ── ADR-068 storage buffer, ADR-049 RHI versioning
ADR-073 window presets (proposed) ── project-config-v1 window block, designer-studio-v1 skins and presets, responsive window-is-media-context, ADR-045 skins
ADR-075 server data in TSX (proposed) ── ADR-058 class B shims, ADR-052 net stacks, async-data-v1 resources, ADR-067 useResource, ADR-050 services
ADR-074 stylesheet environment (proposed) ── ADR-073 presets and simulated fold, ADR-023 FoldInfo, responsive re-resolve rule, use-media-query-v1, animation-runtime paint-only frames
```

[ADR-035](ADR-035-view-transitions.md), [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md), and [ADR-037](ADR-037-self-contained-wasm-designer.md) are listed in the table above but are not drawn in this diagram.

## Adding an ADR

1. Copy the structure of an existing ADR: Status, Date, Related, Context, Decision,
   Consequences, Alternatives, Follow-up.
2. Use the next number after the highest ADR in the table above and a slug, in the form `ADR-NNN-short-title.md` (NNN is the three-digit number). An ADR that would exceed the 600-line docs hard limit is a folder instead: `ADR-NNN-short-title/README.md` keeps the title, `- Status:`, `- Date:` and `- Related:` front matter plus a `## Parts` table, and the section bodies move verbatim into the linked `*.md` parts, keeping their heading numbers (see [ADR-050](ADR-050/README.md)).
3. Update the table above. For a folder ADR, link its `README.md`.
4. If it supersedes an ADR, update the old file's status and link the replacement.
