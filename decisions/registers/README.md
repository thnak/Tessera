# Decision registers

A decision register is the living entry point for one subsystem area. Each register links the
ADRs whose metadata `Area` names it, grouped by status (generated from ADR metadata), and
carries that area's open questions and recorded decisions moved out of the old repo-wide
`docs/reference/open-questions.md` register. The ADR index, metadata schema, status
definitions and supersede/amend rules are in [decisions/README.md](../README.md).

Reading a register is enough to know what is in force: superseded decisions are listed under
`Superseded or withdrawn` with the replacing ADR, so no chain walk is needed. The decision
lists are maintained by `python3 -B scripts/gen_adr_index.py --write`; the entries after
`Open questions and recorded decisions` are hand-maintained.

## Register index

| Area | Register | Open-question sources | Questions | Resolved or superseded | Deferred |
|---|---|---:|---:|---:|---:|
| Animation | [animation](animation.md) | 4 | 26 | 7 | 19 |
| Application framework | [app-framework](app-framework.md) | 6 | 31 | 26 | 5 |
| Compiler | [compiler](compiler.md) | 5 | 45 | 44 | 1 |
| Components | [components](components.md) | 6 | 31 | 19 | 12 |
| Design-time | [design-time](design-time.md) | 2 | 6 | 4 | 2 |
| Governance | [governance](governance.md) | 2 | 10 | 8 | 2 |
| Layout | [layout](layout.md) | 2 | 10 | 8 | 2 |
| Media | [media](media.md) | 1 | 5 | 0 | 5 |
| Platform | [platform](platform.md) | 5 | 34 | 27 | 7 |
| Rendering | [rendering](rendering.md) | 4 | 26 | 22 | 4 |
| Runtime | [runtime](runtime.md) | 13 | 76 | 61 | 15 |
| Styling | [styling](styling.md) | 1 | 6 | 6 | 0 |
| Tooling | [tooling](tooling.md) | 10 | 46 | 41 | 5 |
| **Total** | | **61** | **352** | **273** | **79** |

## Unblocking the next implementation round

These are the decisions the next coding round needs before it starts; everything else above is either already decided in its source document or explicitly deferred past V1. Each line names the decision and the source that owns the contract.

- **specs/jsx-intrinsics-v1/react-compat.md#9** — Q9: VirtualList/VirtualGrid take a .map child plus an itemTemplate IR field; stickyHeaders stays deferred until header marking exists. _(react-compat.md section 6 Q9; the ir-v1 `itemTemplate` addition landed.)_ **Implemented:** lowering (`TESSERA_IR_VIRTUAL`/`TESSERA_IR_LIST_KEY`, 32 px estimate injection) and codegen window emission (`emit_virtual.*`, `apply_virtual_<n>`); tests `codegen_virtual`, `codegen_virtual_runtime`; collection events, generated scroll wiring and measure feedback remain.
- **specs/jsx-intrinsics-v1/react-compat.md#14** — Q14 option O2: user-component children lower to a static Children slot on the Component node; no general children prop. _(react-compat.md section 6 Q14 (section 4.3); component-model-v1.md.)_ **Implemented:** `NodeKind::Slot` + validator rules (`TESSERA_IR_SLOT`/`TESSERA_IR_CYCLE`), lowering of `{children}` in `src/compiler/lowering`, and codegen composition (`src/compiler/codegen/src/nodes/emit_composition.cpp`: host node + callee struct member, caller-owned slot content, `build(parent, slot)` overload, child-first lifecycle); goldens `tests/golden/codegen/{Card,CardPage}.*`; tests `codegen_composition`, `codegen_composition_runtime`. Deferred: component props/callback props, conditional or looped instances, instances inside list templates.
- **design/accessibility.md#2** — Speak the AT-SPI2 D-Bus wire protocol directly from a minimal in-tree client (no libatspi/glib), implementing Application/Accessible/Action/Component/Text/Value plus focus/state/property events. _(ADR-012 static linking + no-LGPL rule; documented in the bridge layer)_ **Implemented:** `tessera_accessibility` (codec, auth, mapping, interfaces, events; spec §12.1); tests `a11y_*`; the `AtspiSession` handshake + pumped worker thread remain.
- **design/accessibility.md#3** — UIA providers are COM objects created and owned by one dedicated MTA bridge thread; the UI thread publishes bounded snapshots and never calls into UIA. _(ADR-021 no UI-thread blocking extended to the a11y bridge; COM MTA rules)_ **Implemented:** the MTA `UiaBridge`, allocation-free `SnapshotHandoff`, the provider surface and the Windows-only COM adapter (spec section 12.2); tests `a11y_uia_*`. Next: `WM_GETOBJECT` host wiring and UIA events.
- **design/text.md#5** — Ship ICU with reduced, statically linked data (locale + break-iteration data built at configure time); no runtime language packs. _(G-16/Q-15 in app-completeness-gap-resolutions-v1.md; ADR-012)_ **Implemented (option OFF):** static ICU 76.1 + reduced blob (17.3 MB / 22 locales) with `udata_setCommonData`, a UAX #29/#14 break API, and manifest-validated locale negotiation; tests `icu_locale_pack`/`text_breaks_parity`/`locale_resolver`. Remaining: the full greedy wrap on UAX #14, then flipping the option on in CI.
- **specs/forms-and-validation-v1.md#4** — Field stays a library component (no intrinsic wrapper); codegen emits its props through the ordinary component path. _(forms §5 + Q-09)_ **Implemented:** library components injected from `"tessera"` imports, `apply_props()` value props + callback props as payload-record `std::function`, and typed prop diagnostics; tests `forms_lowering`/`forms_codegen`/`forms_codegen_runtime`. Next: the `Form` library component and its generated state binding.
- **design/dirty-rendering.md#1** — V1 supports render-side damage with full-frame present only; no per-platform or per-compositor damage-rect path is required or implemented. _(D4 + ADR-018 §4: damage is render-work reduction; the present path stays the correctness baseline.)_
- **design/performance.md#3** — One `renderScale` per window in V1, recomputed when the window's monitor/DPI changes; per-monitor scale is not implemented. _(Deferred trigger: multi-window/multi-display rendering is scheduled (P2) or a mixed-DPI app needs per-monitor scale; ADR-020 §9 re-queries DPI today.)_ **Implemented:** `ui/scale/window_render_scale.hpp`; test `scale_state`; per-monitor scale still deferred.
- **design/window-resize.md#5** — Text rasterizes at the window's device scale and re-rasterizes on DPI change; scales quantize to 0.25 steps (1.0/1.25/1.5/2.0) with one atlas per scale. _(ADR-020 §9 plus the golden scale matrix in antialiasing.md §7 and ADR-009; per-scale atlas keeps goldens deterministic.)_ **Implemented:** `ui/scale/render_scale.hpp` + `ui/text/scale_glyph_atlas.hpp`; tests `scale_quantize`/`scale_state`/`scale_atlas`/`text_renderer_scale`; `TextRenderer` selects its atlas by ladder step.
- **design/game-loop.md#2** — V1 interpolates only paint-time visual state (transform, opacity, color) between ticks; layout boxes and text advances stay discrete per tick. _(game-loop section 3.1 and animationInterpolation (runtime-config); ADR-018 keeps scene bounds authoritative, avoiding render-rate relayout and hit-test drift.)_ **Implemented:** alpha helper + tick sample model + `paint::PaintView` seam + `FramePipeline::tick(root, dt, alpha)`; damage covers interpolated boxes; tests `fixed_step`/`frame_pipeline_*`/`animation_pipeline`. Driver wiring and spring samples remain; the duplicate-present suppression (game-loop.md §3.2) is implemented for the interpolated box only.
- **design/security.md#1** — Run the compiler in-process in V1 with enforced resource limits (file size, component count, nesting/loop depth) plus fuzzing; no seccomp or Job Object sandbox. _(security.md section 3 already mandates bounded resources and fuzzing; the compiler is build-time direct C++ (ADR-024), so a sandbox wrapper adds no V1 guarantee. **Implemented (front end):** the five `jsx::Limits` (file size 1 MiB, 200k tokens, depth 128, 100 diagnostics, 64 components) with stable `TESSERA_JSX_LIMIT_*` codes, `excerpt()` 32-byte and sink 256-byte text caps so hostile input cannot bloat a report, a file-wide UTF-8 pre-scan that stops once the report is full, and the deterministic stress corpus (`compiler_limits` plus `jsx_adversarial`); docs/design/security.md sections 3.1 and 3.2 record the table and the four downstream budgets (IR depth/nodes, IR-JSON depth, lowering height, codegen bytes/identifier) the other compiler lane still adds.)_
- **specs/headless-automation-v1.md#1** — V1 harness protocol is JSON-lines on stdin/stdout only, with no socket or token; the spawning process is the trust boundary. _(ADR-027 item 5 permits stdio or socket; stdio is local-only with no auth surface (devtools owns the socket/token path).)_ **Implemented:** `tessera_harness` codec (`src/harness/`, `include/tessera/harness/`), spec §6.1; tests `harness_*`; the stdio adapter, executor loop and CLIs remain.
- **specs/automation-ids-v1.md#1** — hash64 = first 8 bytes of SHA-256 over the salted UTF-8 key, implemented in-repo with known-answer tests; project_salt = the tessera.json namespace. _(Deterministic across platforms with no new dependency (ADR-013/notices); namespace is required and stable (ADR-014).)_ **Implemented:** `tessera_automation` — in-tree SHA-256 (`sha256.hpp`) and `hash64`/`make_ui_id_key` (`id.hpp`); tests `automation_sha256`, `automation_hash_id`.
- **specs/automation-ids-v1.md#2** — Snapshot order is tree preorder (document order); hidden/offscreen nodes are omitted unless the caller passes includeHidden. _(Deterministic and debuggable; section 5 requires stable order and (UiId, ItemKey) for list items.)_ **Implemented:** `automation::build_snapshot` + canonical serializer (`snapshot.hpp`, `snapshot_json.hpp`); tests `automation_snapshot`, `automation_snapshot_json`.
- **specs/automation-ids-v1.md#3** — Keep computed source-path/keys UiIds as the default; explicit automationId overrides a node's UiId and must be unique. Explicit-only is rejected. _(Sections 2 and 3 already define the override; explicit-only would leave every generated node unspecified.)_ **Implemented:** `assign_ui_ids`/`assign_component_ids` with `DuplicateAutomationId`/`IdCollision` diagnostics (`id.hpp`); test `automation_hash_id`.
- **specs/virtualization-v1.md#1** — Unmeasured items estimate 32 px main size; a real measure replaces the estimate in the prefix sum and shifts only the suffix after that key, re-anchoring on (item_key, offset). _(Spec section 4 already defines prefix sums plus refine-on-measure; 32 px matches the section 10 IR example estimateSize. Deterministic and no relayout of measured items.)_ **Implemented:** `virtualization::ItemGeometry`/`reanchor_scroll` (`include/tessera/ui/virtual/`, `tessera_virtual`); tests `virtual_geometry`, `virtual_geometry_scan`, `virtual_anchor`. Visible-range integration landed too: read-only `VirtualDataSource` + fixed-capacity `KeyIndex`, bounded `NodeRecycler` (`ui.virtualListPoolCap`, clean-on-acquire, stale-lease rejection) and `VirtualRange` (release/build over the overscan window, re-anchor relative to the first visible item, 10k-item allocation-free churn); tests `virtual_data_source`/`virtual_key_index`/`virtual_pool`/`virtual_range`/`virtual_range_measure`/`virtual_churn`.
- **specs/virtualization-v1.md#4** — Item state lives in an explicit keyed store owned by the component and keyed by VirtualItemId; the data source stays a read-only model and recycled nodes hold no item state. _(Section 2 requires state that survives scrolling to live outside recycled nodes; section 3 says build must not read recycled state, so the store is the only safe owner.)_ **Implemented:** `virtualization::ItemStateStore` with deterministic LRU eviction (`item_state_store.hpp`); tests `virtual_state`, `virtual_allocations`.
- **specs/error-boundaries-v1.md#2** — Auto-retry stays off by default; when maxAutoRetries is above 0 use fixed backoff 250 ms doubling, capped at 4 s, max 5 attempts, then TESSERA_BOUNDARY_LOOP disables it. _(Section 4 requires bounded and logged retries plus loop protection; backoff on the fixed-step clock keeps tests free of wall clock.)_ **Implemented:** `ui/boundary/retry_policy.hpp` as a pure state machine with injected time ("at most five retries", the only reading that reaches the 4 s cap); tests `boundary_retry`, `boundary_model`.
- **specs/shader-manifest-v1.md#2** — Not in V1: validation rejects any manifest whose stages include compute until a core compute consumer exists; the stage value stays reserved in the schema. _(No V1 pipeline uses compute and manifests are build-time validated (section 5); rejecting early beats silently accepting an untested path.)_ **Implemented:** `tessera_schema` manifest loader/validator with the typed `ComputeStageUnsupported` code (spec §9); tests `manifest_*`; `tools/shaders/manifest.json` is checked by `tools/shaders/manifest_check.cpp` before every `glslc` rule (spec §5).

## Updating a register

1. Answer the question in its source document first (that section is normative); then update
   the matching entry in the area register in the same commit. If the answer becomes an ADR,
   link the ADR from both places.
2. A deferred item moves to resolved only when its trigger fires. A resolved decision that
   turns out to be contentious gets a new ADR that supersedes or amends the old one.
3. New specs and design notes with an `Open questions` section add it to the matching area
   register in the same change.
4. Change ADR metadata in the ADR itself, then run
   `python3 -B scripts/gen_adr_index.py --write` to refresh the generated lists; the
   `decisions` gate rejects stale blocks or a missing register.
