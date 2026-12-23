# V1-M2 Compiler and animation ([milestone 2](https://github.com/thnak/Tessera/milestone/2)) — Big Step C

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

Acceptance: a `useState`/`useEffect`/`useRef` screen regenerates without losing developer C++.

- [x] JSX/TSX front end + Tier-1 rules — `src/compiler/{analyzer,rules}/`.
- [x] `bind::` extractor + IR — `src/compiler/{ir,lowering}/`.
- [x] C++ codegen (one path: the ADR-040 generated base) — `src/compiler/codegen/`,
      `tools/codegen/`.
- [x] Acceptance — `samples/compiler-demo/Demo.tsx` plus its developer class
      `samples/compiler-demo/Demo.cpp`, regenerated with the developer class untouched.
- [x] Animated values (tween, spring, `onComplete`, reduced motion live on Windows), CSS end events,
      `SpringRuntime` in the frame pipeline — `src/ui/animation/`, commits `a76165f`, `a075170`.
- [x] #157, #209, #210, #218, #219 (one canonical codegen path): ADR-040 emits
      `gen::<Component>Base<Self>` plus a scaffolded developer class; the legacy output, the
      merger and `EmitMode` are deleted — `src/compiler/codegen/src/component/emit_base.cpp`,
      `tests/unit/codegen_base_tests.cpp`, `tests/golden/codegen/*.g.hpp`.
- [x] #211 (docs describe the one path) — closed by #335 (ADR-008 superseded, workflow guide, compiler.md, jsx-subset, CLAUDE.md, AGENTS.md).
- [x] #81/ADR-048: embed the compiled stylesheet blob as a `constexpr` array (serializer/loader
      landed) — no `TESSERA_CG_STYLESHEET_NOT_EMBEDDED` for embedded sheets —
      `src/compiler/codegen/src/module/emit_stylesheet_embed.cpp`,
      `tests/unit/codegen_stylesheet_embed_tests.cpp`.
- [x] #81/ADR-048: `AppHost` registers embedded sheets in import-graph order, library CSS in
      `@layer tessera-ui` — cascade-order test — `src/app/host.cpp`,
      `src/ui/style/stylesheet/compiled_stylesheet.cpp`, `tests/unit/app_host_stylesheet_tests.cpp`,
      `tests/unit/compiled_stylesheet_tests.cpp`.
- [x] #81/ADR-048: embed the theme asset through the same blob — loads without parsing —
      `src/ui/style/theme/theme_asset_blob.cpp`, `src/compiler/codegen/src/module/emit_theme_embed.cpp`,
      `src/app/host_theme.cpp`, `tests/unit/{theme_asset_tests.cpp,app_host_theme_tests.cpp}`.
- [x] #201/ADR-048: startup benchmark comparing the embedded blob with runtime parse — counters,
      not wall clock — `tests/benchmarks/stylesheet/` (`benchmark.css`, `benchmark_paths.cpp`,
      `benchmark_counters.cpp`), baseline `tests/golden/perf/stylesheet_benchmark.json`, opt-in
      ctest `stylesheet_startup_benchmark` behind `-DTESSERA_BENCHMARK_STYLESHEET=ON`; result in
      `docs/specs/compiled-stylesheet-v1.md` §1 (4488 fewer prepare allocations and 3.78 MB less
      churn for the identical cascade, at a 63 % larger payload).
- [x] #271: transition declarations and the computed-style animation bridge run in the frame
      pipeline — `src/ui/animation/style_bridge.{hpp,cpp}` (`StyleBridge::sync` diffs each rendered
      node's computed style and calls `start_style_transitions`), `parse_style_transitions` in
      `animation_style.cpp`, the `FramePipeline::sync_style` hook, `AppHost` installing the sheet's
      `@keyframes` with `set_style_keyframes`, decision record in
      `docs/design/animation-runtime/` §9, tests `transition_wiring` and the app-host
      `css_animation_starts_from_the_installed_keyframes` case. The five transition rows in
      `stylesheet-property-status-v1.md` §8 are `applied`.
- [x] #158: ADR-051 accepted; #70 leftovers, one slice each: cross-file props aliases; object-literal prop defaults; stable
      component identity (inserting a component keeps other ids and goldens) — stable identity
      landed (`src/compiler/ids/src/assign_identity.cpp`, `tests/unit/ir_ids_stability_tests.cpp`)
      and cross-file props aliases landed
      (`src/compiler/lowering/src/type_alias_table.cpp`, `tests/unit/lowering_props_alias_tests.cpp`);
      the IR record type + spec landed (ADR-051 slices 1-2:
      `src/compiler/ir/include/tessera/compiler/ir/types.hpp`, `IrModule.types` sorted by name,
      `ExprKind::Record`/`make_record`, `src/compiler/ir/src/{types,validate_record,
      validate_record_value}.cpp`, spec `docs/specs/ir-v1.md` §2.2/§4.3 with §9/§9.1/§12 in
      `docs/specs/ir-v1-expr.md`, `irVersion` stays 1 and a module without records is byte-identical,
      tests `ir_record_writer`/`ir_record_table`/`ir_record_value`).
      Slice 3 (object-literal lowering for `useState` initials and prop defaults) landed in
      `604cfe212` (#339, `tests/unit/lowering_record_value_tests.cpp`); slice 4 (codegen struct +
      designated initialization) and slice 5 (evaluator parity, `tests/unit/ir_eval_record_tests.cpp`)
      followed (#833/#834 series; `codegen_record_*` tests); #158 closed 2026-11-15.
- [x] Scene-side `EventType::Scroll` for virtual collections — dispatch test —
      `include/tessera/ui/scene/event.hpp`, `tests/unit/scene_scroll_event_tests.cpp`.
- [x] Dynamic `orientation`/`columns`/`overscan` on virtual lists/grids — codegen runtime test —
      `src/compiler/codegen/src/plan/emit_virtual_geometry.cpp`,
      `tests/unit/codegen_dynamic_virtual_tests.cpp`, `tests/golden/codegen/dynamic/`.
- [x] Codegen emission of vector payloads (`PaintKind::Vector`) — generated golden —
      `src/compiler/codegen/src/media/emit_vector.cpp`,
      `tests/unit/codegen_vector_payload_tests.cpp`,
      `tests/gpu/codegen_vector_paint_golden_tests.cpp`,
      `tests/golden/baseline/codegen/vector_payload_cpu.png`.
- [x] #1159 (follow-up of #545): SVG paint-server gradients and `<text>` in the `<svg>` rewrite.
      Gradients `linearGradient`/`radialGradient` in `<defs>` (`href` inheritance, stops,
      units/spread/transform) resolve to canonical `Path` descriptors, decode to `GradientPaint`
      in `svg_loader` and rasterize on the CPU route with gradient-keyed textures
      (`src/rendering/path/{thorvg_svg_loader,thorvg_path_rasterizer,path_texture_key}.cpp`,
      `src/compiler/analyzer/src/svg_gradients.*`, `src/compiler/codegen/src/emit_vector_gradient.*`,
      `tests/unit/{svg_loader_gradient_checks,jsx_svg_gradient_tests,codegen_vector_gradient_tests}.cpp`).
      `<text>` maps to a positioned host `Text` with `baselineOffset` (`svg_text.*`, `paint_text.cpp`,
      `tests/unit/{jsx_svg_text_tests,paint_text_tests}.cpp`), the svg-family alias rows are mapped, and the lavapipe
      `svg_elements` golden covers linear/radial gradient, text and stroke-gradient cells
      (`tests/gpu/svg_elements_golden_tests.cpp`, `tests/golden/gpu/svg_elements.png`).
- [x] Codegen emission of image payloads (`PaintKind::Image`) and the project image bundle: a
      literal `src` is the embedded-asset name, `alt` maps to `aria-label`/`role=presentation`,
      `decodeSize` to `decode_original`, and `assets.images` compiles to `<module>_images.hpp` that
      the host paints through `detail::ImageStack` (#1299 slice 1) — `src/compiler/codegen/src/media/emit_image.cpp`,
      `tools/codegen/{regenerate_images,project_assets}.cpp`, `src/app/window_image.cpp`,
      `tests/unit/{codegen_image_tests,project_images_tests}.cpp`,
      `tests/gpu/app_window_image_tests.cpp`.
- [x] Responsive image sources (#1299 runtime + `srcSet`): `PaintImageStyle::sources` selects the
      smallest density covering the box at the device scale and falls back through the chain on a
      failed load; a `<source media>` query is parsed once per text and evaluated against the host's
      `MediaContext`, and the paint cache keys on the selected candidate and a media fingerprint so a
      breakpoint, theme or DPR change re-selects — `include/tessera/ui/paint/image_source.hpp`,
      `include/tessera/ui/paint/image_media.hpp`, `src/ui/paint/{paint_image,image_media,image_source_resolve}.{cpp,hpp}`,
      `tests/unit/{image_source_tests,image_media_tests,paint_image_sources_tests}.cpp`. A `w`
      `srcSet` may carry `sizes`, resolved per viewport condition to the width its `w` is measured
      against (`image_sizes_width`), with the paint cache folding that width too. Candidates carry a
      priority `group` and `ResponseSources::group_sizes`: the selector takes the density winner of
      the **first group that matches**, so a `<picture>`'s matching `<source>` beats the `<img>`
      fallback at any density and each group resolves its own `sizes`
      (`image_source_tests`, `paint_image_sources_tests`); a plain `srcSet` is one group and is
      unchanged. The front-end `<picture>`/`<source>` rewrite lowers onto these groups (ADR-092):
      one media-less `<source srcSet sizes>` folds onto the `<img>`, every other shape becomes the
      structured `Image sources={[...]}` prop with the `<img>` as the trailing fallback group
      (`src/compiler/analyzer/src/svg_picture.cpp`, `src/compiler/lowering/src/node_image_sources.cpp`,
      `tests/unit/jsx_svg_tests.cpp`), and a `<source type>` outside PNG/JPEG/WebP is dropped at
      build with a `TESSERA_JSX_PICTURE_SOURCE` warning (decision 2; `tests/unit/codegen_cli_warning_tests.cpp`).
      Per-target format filtering (#1359) uses the decode-capability table
      (`include/tessera/compiler/image_capabilities.hpp`, `FrontEndOptions::image_target`,
      `CodegenOptions::image_target`, `tessera_codegen --target` from `app.targets`): the warning
      names the source and the target, and a picture left with no source for the target is an
      error (`jsx_svg_tests`, `codegen_image_tests`, `codegen_cli_warning_tests`). `onLoad`/`onError`
      landed in #1358 (ADR-098). Remaining under #1359: per-target asset-bundle filtering once a
      target decoder set differs (e.g. AVIF through the #1791 decoder registry); the V1 `windows`
      and `linux` rows both decode PNG, JPEG and WebP.
- [x] #226: Focusable `View`: `tabIndex`, `autoFocus`, `onFocus`/`onBlur`/`onKeyDown`, `ref.focus()`. Evidence: `focusable_view` (`tests/unit/focusable_view_tests.cpp`), `schema_golden`; spec [common-and-events.md](../../docs/specs/jsx-intrinsics-v1/common-and-events.md) section 4.
- [x] #229: Inline spans in `Text` (per-run class, `onClick`, `role="link"`) —
      `src/compiler/lowering/node_children.cpp` (span children + synthetic runs, `TESSERA_JSX_SPAN_*`),
      `src/compiler/ir/src/validate_node.cpp` (`TESSERA_IR_SPAN`), `src/compiler/codegen/src/nodes/emit_node.cpp`
      (`PaintData` text + `PaintSpan` byte ranges), `src/ui/paint/paint_text_spans.cpp` (per-run weight/italic/
      colour, wrapping across spans), span run rects for hit testing, a11y link children;
      `alias_style_defaults` for b/strong/i/em/code and `a` → `role="link"`; specs
      `elements-basic.md` §2.1, `html-aliases.md`, `ir-v1.md` §3.6/§9/§10; tests
      `lowering_inline_span`, `ir_inline_span`, `codegen_span`, `paint_text_span`, `a11y_span`.
- [x] #231: User component instances inside list templates and conditionals, and list-typed props —
      design in `docs/design/compiler-node-state.md` (one `gen::<Callee>` per instance; a conditional
      instance keeps its object in the caller and only its host node moves into the branch slot, a
      keyed list item owns one instance inside its keyed record), codegen
      `src/compiler/codegen/src/emit_instances*.cpp`, goldens `tests/golden/codegen/instances/`,
      tests `codegen_instances` + `codegen_instances_runtime` (state survives reorder, key removal
      unmounts, per-item presence, list-typed prop); open decision on conditional-instance
      destroy-vs-keep-alive recorded in #283.
- [x] Spikes that decide the Proposed ADRs 064 to 067 (each lands off by default and records
      evidence in its ADR): #658 behavior hook vertical slice, #659 custom hook expansion on a
      fixture corpus, #660 React port corpus measurement, #661 Suspense and transition on a fake
      resource. #658 done: the engine seam, the registry, `press_feedback`, the built-in hook
      manifest reader, the analyzer, IR `behaviors`, the generated base's behavior surface, the
      shared `behavior::Instance` and the preview wiring all land off by default (PRs #678, #679 and
      the #658 landing). The spike found three defects that made the path unreachable — the lowering
      dropped `component.behaviors`, a behavior output had no `beh::<name>.<field>` reference form,
      and the evaluator's scope had no `beh::` entries — and one spec rule that was wrong: a
      hash-only `update` never fires for a behavior with no options, so the seam has a second
      scene-driven `refresh` trigger. Evidence in
      [ADR-064](../../decisions/ADR-064-astryx-style-component-system.md) and
      [`behavior-hooks-v1.md`](../../docs/specs/behavior-hooks-v1.md) sections 8 and 10. #662 done: a role-token theme source builds to plain CSS custom
      properties in `@layer` and the engine's own cascade resolves it in light, dark and high
      contrast (`theme_source`, `docs/specs/theme-source-v1.md`); the evidence and the three engine
      gaps are recorded in ADR-064 item 6.
- [x] Behavior hooks in the front end: spec #638, analyzer and lowering #639, code generation
      #641 — all closed; the slices landed ahead of ADR-064's Acceptance (the ADR itself stays
      Proposed, item 6 Accepted).
- [x] #1890: `useMenuAim` menu-aim hover intent (ADR-144, `docs/specs/use-menu-aim-v1.md`): pure
      triangle geometry (`menu_aim_geometry`), native state machine with 150 ms idle and a
      host-owned wake deadline (`menu_aim`, `DeadlineTable`, `MenuAimArbiter`), manifest/registry
      entry, effect dependency support for behavior outputs, MenuItem submenu hover intent,
      HoverCard/Tooltip gap grace, and Studio workbench menus via `menu-aim.js` (Node manual-clock
      geometry/state trace in `preview_workbench_menus`).
- [x] Custom hooks by inlining: #645 expansion pass, #646 diagnostics, #647 typings, member
      names and preview state carry, #648 documentation sweep — all closed; landed ahead of
      ADR-065's Acceptance (the ADR itself stays Proposed).
- [ ] React core additions (ADR-066, Proposed on purpose per owner direction 2026-11-22, so its
      items are open): #651 cheap acceptances **done** (arrow components, `export default function`,
      `import React`, `memo`, `StrictMode`/`Profiler`, `useId`, `useLayoutEffect`, the safe
      `useMemo`/`useCallback` forms, `??`/`?.` as the additive `coalesce`/`optionalField` IR kinds,
      and the `id`/`aria-labelledby` schema pair `useId` needs; corpus 25→33 front end, 12→20
      pipeline; evidence in ADR-066 "Step 1 evidence"), #652 control flow in handlers **done**
      (`if`/`else` as the additive `If` action reusing `guard`, `else if` nested, a handler `const`
      inlined, an early `return;` ending its list; corpus 33→34, 20→21; evidence in ADR-066 "Step 2
      evidence"), #653 list and string expressions **done** (`filter`/`slice` as the additive
      `listFilter`/`listSlice` kinds, `.length` as the existing `length(...)` call, the total string
      methods as calls with the receiver first, and `{ ...state, x }` as the additive `recordUpdate`
      kind; corpus 34→38, 21→24; evidence in ADR-066 "Step 3 evidence"), #654 limited
      `useReducer` and static `useContext` **partly done**: the reducer form parses (`switch`/`case`/
      `default` as a statement form, a two-parameter module-scope helper, and a helper whose body
      declares a `switch` is parsed rather than skipped), the form is recognised
      (`TESSERA_REACT_REDUCER_FORM` for anything outside it), and it lowers to one state cell plus
      one handler per action type with a dispatch table, so `dispatch({ type: "x" })` is a
      `Dispatch` action. Corpus 38→39, 24→26. Static `useContext` landed in #802 and
      text-position record reads in #833, so `{state.count}` generates. The reducer's state
      parameter is now bound by identity, not spelling (`s` in the helper reads the `state`
      binding's cell, and shadows a same-named `useState`), and `{...state, count: state.count + 1}`
      lowers as a computed-field record update.
- [x] Pending UI (ADR-067, Accepted 2026-11-28): spec #655, front end and engine behaviors #656
      (preview support #657 belongs to V1-M4). #656 slice 3 landed: `useResource` (typed scalar
      `.data`, `.status`), `useDeferredValue`, `useTransition` end to end from TSX through the
      evaluator and generated C++ (`codegen_pending_tsx`), the boundary keeping its old subtree
      while a transition is pending, and a fix for Suspense fallback ordinals (a binding after a
      boundary got its neighbour's mask). The remaining four items (`.error` generated form,
      typed `.data` from the data-store adapter, resources in effect dependency lists, host
      `ResourceView` binding) all landed in #956 (decisions 16-20 of
      `docs/specs/pending-ui-v1.md` §12, tests `codegen_pending_provider`/`pending_resource`);
      decisions 10-15 stand resolved there, and #655/#656 are closed.

## Added 2026-12-15 (priority track, ADR-139)

- [x] `AnimatePresence` — [#1808](https://github.com/thnak/Tessera/issues/1808): lowering/IR
      (`presence_lowering.cpp`), generated state machine with reversal/retarget, `layout="keep"|"pop"`,
      `mode="wait"` hiding, exit caps + `TESSERA_PRESENCE_TIMEOUT`, reduced-motion/battery-saver
      instant paths and exiting-node scene gates; proof in `tests/golden/codegen/Presence.g.hpp`,
      `tests/unit/codegen_presence_tests.cpp` and `tests/unit/codegen_presence_runtime_tests.cpp`.
      Layout animation (§3.7) is tracked by #1809.
- [x] `layout-animation` (FLIP, budgeted size) — [#1809](https://github.com/thnak/Tessera/issues/1809).
      Property + position (FLIP) slide (slice 1), size tween with bounded relayout, CSS
      layout-property opt-in, `layoutAnimationMaxNodes` and diagnostics (slice 2), and the
      remainder: view-transition-update and hidden/occluded-window `snap_next` wiring on the
      `AppHost` and window-driver paths, the low-power signal (`AppHost::set_low_power` /
      `WindowHost::set_low_power`, keeping position and dropping size), the lavapipe contact sheet
      `tests/golden/gpu/layout_animation.png` (`layout_animation_golden_tests`), and the signal /
      window-driver proofs `layout_animation_signal` and `app_window_layout_motion`. No OS
      power-state producer sets the signal yet.
- [x] View-transition compositor — [#1810](https://github.com/thnak/Tessera/issues/1810). Slice 1: capture/compose machinery (cross-fade, wipe, slide), budget/skip/interruption, idle after Finished, null-backend tests. Completed: circle-reveal SDF mask (`view_transition.frag` + `view_transition_pipeline_desc`, degrades without RHI 1.27), window-driver wiring (`WindowHost::start_view_transition`, `src/app/window_view_transition.cpp`, `app_window_view_transition_tests`), lavapipe golden (`tests/golden/gpu/view_transition_compositor.png`).
- [x] `SharedElement` and the `Navigator` default — [#1811](https://github.com/thnak/Tessera/issues/1811):
      `viewTransitionName`/`SharedElement` lowering, `view-transition-name/fit/clip`, capture,
      pairing/sampling, split host capture lifecycle and presence suppression, `ViewTransitionGpu`
      /`SharedElementCompositor` with the Vulkan `shared_element_group` pipeline, `NavController`
      route-transition hook with `sharedElements`/per-route opt-outs and `NavViewTransitionBridge`;
      proof in `shared_element`, `view_transition_shared`, `view_transition_environment`,
      `view_transition_pseudo_style`, `lowering_shared_element`, `app_host_view_transition`,
      `appfw_navigation` and the lavapipe golden `shared_element_golden`. `WindowHost` routes shared elements:
      `WindowHost::start_view_transition` starts the host's controller, `ViewTransitionGpu` is attached to it
      per device generation (`src/app/window_view_transition.cpp`), captures are submitted before the frame
      that composes them, and the compose pass draws the root pair and the groups over the painted new UI
      (`app_window_view_transition`, shared-element midpoint case). The old window-level controller and its
      previous-frame capture are gone. `startViewTransition(update, options)` is a handler statement
      ([ADR-151](../../decisions/ADR-151-start-view-transition-in-handlers.md), lowering, codegen and
      `codegen_view_transition_tsx_runtime`). `<Navigator>` is a TSX element
      ([ADR-152](../../decisions/ADR-152-navigator-route-transitions.md); `samples/navigator`,
      `navigator_demo --auto`). Open: the `vt.finished` / `vt.skip()` handle and a per-route effect. [`samples/view-transition`](../../samples/view-transition/README.md) is the
      runnable check (`view_transition_demo --auto`, a ctest on the lavapipe lane); it also pinned a pre-warm
      bug: the circle-clip pipeline was never installed for a window driven by `pump_once` or idle after
      its first frame, so the first transition was always a cross-fade (fixed: `collect_ready`).
- [ ] Hook and animation docs match the compiler — [#1794](https://github.com/thnak/Tessera/issues/1794) (PR #1795).

- [x] Effect timers, sugar hooks and surface pause — [#1526](https://github.com/thnak/Tessera/issues/1526):
      `setTimeout`/`setInterval`/`clearTimeout`/`clearInterval` in inline effects lower to `startTimer`/`clearTimer`
      on `TimerHost` (injected clock + `TimerQueue`, interval clamp, cleanup/deps/unmount cancel), `useTimeout`,
      `useInterval` and `useDebouncedValue` shim rewrites, `useNow` clock, `{ keepAlive: true }` opt-out, per-window
      `TimerHost` surface pause via `TimerGate` and preview pause parity for background/screen-off platform life;
      tests `appfw_timer_host`, `shim_timer_sugar`, `lowering_timer`, `rules_timer`, `scene_effect_timers`,
      `codegen_timers_tsx_runtime`, `app_window_services`, `app_window_occluded`; spec jsx-subset-v1-jsx.md
      section 12.1 and ADR-104.

## Added 2026-12-18 (ADR-121 lazy init)

- [x] `lazy` is lazy initialization, never code loading — [#1563](https://github.com/thnak/Tessera/issues/1563),
      ADR-121: docs updated across ADR-067, pending-ui-v1 section 7, router-shim-v1, jsx-subset-v1,
      ir-v1, react-core-coverage and compiler-node-state section 2.1; a lazy route element or
      conditional branch builds on first show (`emit_lazy_branches.cpp`, ADR-087 slice 6), an
      ineligible instance is `TESSERA_LAZY_INELIGIBLE` with the reason (`codegen_lazy_tests.cpp`,
      `shim_router_lazy_tests.cpp`), and `mount="idle"` on the route element pre-builds the next
      route from the owner's idle hook (`shim_router_lazy_tests.cpp`). Slot-host lazy branches
      (ADR-121 decision 5) followed: an eligible conditional component instance directly in a
      caller's slot content — including a lazy leaf route in a layout's slot content — builds on
      first show / idle (`emit_composition.cpp`, `emit_lazy_branches.cpp`; `shim_router_lazy`,
      `codegen_lazy`, `codegen_slot_runtime`; `tests/golden/codegen/instances/Shell.g.hpp`), while
      slot content inside a list-item template and callee-level ineligible forms keep named reasons.
      Remaining on #1563: per-route static data registration (ADR-120 tables still install at
      start-up without route/component attribution; needs ADR-120 slice 2 plus a route-to-data
      mapping) and the lazy-image behavior slices (ADR-121 decisions 7-9).

## Added 2026-12-17 (TSX subset foundations)

- [x] ISO C++ numeric types and a type table for `%` and arithmetic — [#1887](https://github.com/thnak/Tessera/issues/1887); land before other IR-changing front-end work. Landed in #1889: `src/compiler/ir/src/numeric_types.cpp`, `numeric_expr_type.cpp`, `src/compiler/eval/src/builtins_numeric.cpp`, `tests/unit/ir_numeric_types_tests.cpp`, `ir_numeric_expr_type_tests.cpp`, `lowering_numeric_warnings_tests.cpp`, `lowering_numeric_types_tests.cpp`, `codegen_modulo_tests.cpp`, `codegen_numeric_cast_tests.cpp`, `ir_eval_binary32_tests.cpp`, `ir_eval_message_tests.cpp`.
- [x] TSX subset gaps from the Instrument mock — [#1884](https://github.com/thnak/Tessera/issues/1884); tracker [#1885](https://github.com/thnak/Tessera/issues/1885). Engine gaps landed (2026-12-18): inline `type` imports, contextual `type`, `as T` assertions, homogeneous tuples, string-literal `Record` keys, `(typeof X)[number]` / `keyof typeof X`, `.findIndex`, `Math.max(...list)` / `Math.min(...list)` spread, `key in map`, generic type aliases and generic components, JSX object spread over declared record types, and bounded `/pattern/.test(text)` regex literals. Mock-side rewrites landed (2026-12-18) over all 26 `.tsx` files: `let`→`const`, inline `.map` arrows, token names instead of JSON imports, DOM/browser code replaced or dropped, and conservative substitutions documented in `tools/reference/instrument-mock/README.md`. `tessera_corpus_measure` front end accepts 26/26 (0 warnings); full-project `tessera_codegen --salt instrument_mock --root .` `--write`/`--check` on `src/main.tsx` exits 0; codegen now lowers `e.target.value` to `TextChangeEvent::target_value` (fixed here, `target_value` had been missing).

## Added 2026-12-18 (ADR-111 handler language follow-up)

- [ ] Handler and state language gaps — [#1533](https://github.com/thnak/Tessera/issues/1533): the
      ADR-111 slices are in (handler `if`/`else`, early `return`, `break`/`continue` and `for...of`;
      block-body `useMemo` folding; array/object spread; `Set` and `Record`/`Map` state with the
      generated `StringMap<T>` runtime; the bare `number` codemod hint). The follow-up adds the
      evaluator `MapValue` (`mapOf`/`mapGet`/`mapHas`/`mapSet`/`mapDelete`/`mapKeys`, map
      `includes`, seeded empty-map zero), the preview zero seed, and derived list loop sources for
      handler loops and render `.map` (array spread `listConcat`, `new Set(list)` `unique`, and
      `Object.keys(map)` `mapKeys`), plus memo object-spread folding through a local setter. Follow-up
      2 adds the parser-folded accumulating `let acc = init; for (const x of list) { acc += ... }`
      form (to `listReduce`), `Object.values(m)` (`mapValues`, evaluator and `StringMap<T>::values()`),
      a direct map loop (keys, `mapKeys`), and a named `Object.entries` rejection pointing at
      `Object.keys`/`m[k]`. Golden corpus 60→62 files, front end 48→51 (82.3%), pipeline 42→44
      (71.0%); react-port 43-file corpus unchanged at 17/7 (26/13 with `--number-as-int`); measurements
      in `docs/design/react-port-corpus-measurement.md`. Follow-up 3 adds the destructured entry forms
      (`for (const [k, v] of Object.entries(m))`, `Object.entries(m).map(([k, v]) => ...)`) and `.size`
      on maps and sets. Follow-up 4 adds handler `switch` and
      `forEach`, destructured fields, the iteration methods of maps and sets and the accumulating loop in a block
      `useMemo` (`lowering_iteration`, `codegen_iteration_runtime`). Remaining: `Object.entries` as a value (no
      pair type), sharing the `Set` key index, the explicit `number` hint (stays by decision: `int`/
      `float` codemod hint), and the private-app measurement (the app is not in this repository;
      measured the available corpora instead).

## Added 2026-12-18 (#1432 custom element runtime sites)

- [x] `<CustomElement>` generated mounting for dynamic sites — [#1432](https://github.com/thnak/Tessera/issues/1432):
      the ADR-028 runtime half is complete (slices 1-7: CPU core, scene bridge, input, semantics/test
      hooks, offscreen rendering, registry/lowering/generated mounting). Static sites previously
      landed; this landing adds conditional-branch and list-template sites: per-item node/prop/
      handler-capture fields, loop item/index props and captures, lifecycle sync with conditional
      park/unpark, keyed reorder/removal/revival parking with a parked-row teardown guard, list
      teardown detach for non-parking/windowed/virtual/presence rows, event/input sink dispatch
      through the live item record, and `unmount_elements` across live, exiting-presence and parked
      elements (`emit_custom_elements_{declarations,dynamic,items}.cpp`, `emit_custom_elements.cpp`,
      `emit_custom_elements_dispatch.cpp`, `emit_list.cpp`, `emit_virtual.cpp`, `emit_presence*.cpp`;
      tests `codegen_custom_element_dynamic`, plus the existing static `codegen_custom_element_tsx`
      and runtime custom element suites). Remaining: a `<CustomElement>` inside a retained inner
      list (`#1191`) is rejected by name; inline composition and ADR-093 `native=` are explicitly
      out of scope (`#1393`), so #1432 closes with #1393 tracked separately.

## Added 2026-12-18 (#1235 payload and effect follow-up)

- [x] Inline effect bodies: cleanup and event payload expressions — [#1235](https://github.com/thnak/Tessera/issues/1235):
      inline `useEffect` cleanup handlers (no `bind::` region) with cleanup-before-next-effect and
      unmount ordering (`codegen_inline_effect_tsx_runtime`), `e.value` to service/store actions,
      scalar callback values in every action expression, and every readable field of the event
      payload records exposed to handler expressions with named diagnostics for unsupported forms
      (`emit_payload_fields.cpp`, `payload_fields_1235_tests`). Remaining: reducer dispatch
      payloads stay refused by ADR-066 item 4 (`TESSERA_REACT_REDUCER_FORM`, pinned by
      `effect_payload_1235`).
