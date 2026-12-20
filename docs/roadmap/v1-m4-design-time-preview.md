# V1-M4 Design-time preview and playground ([milestone 4](https://github.com/thnak/Tessera/milestone/4)) — Big Step D

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

Acceptance: a screen previews in a browser and matches native output within the golden tolerance.
Stages P0-P7 are planned in `docs/design/reference-equantic-ui.md`.

**This is the design-time milestone**: everything a developer uses before the app ships (the browser
preview, the studio that edits a project folder, the MCP adapter, devtools). Runtime and shipping
concerns live in V1-M5 and later. Since 2026-11-16 the preview pages are merged into one
studio `index.html` (#392, PR #420), and since 2026-11-17 that shell is React 19 + Vite (ADR-054,
#422); the folder IDE (#391) and the workbench (#584, W0-W5 landed in PR #586) build on it. The
order below is the farm order. #397-#399 (stack overflow and quadratic lowering on untrusted input,
from the #198 review) are closed, so #390, #391 and the MCP folder tools can feed untrusted files to
that code.
The Wasm studio stays single-threaded (ADR-045 decision 5); a separate multi-threaded studio site is a later,
owner-planned item and is not part of this milestone.

**State on 2026-11-27:** every P0-P7 stage, the studio shell, the folder IDE's IO layer, live edit,
device profiles, the workbench dock and the studio-side mock services have landed. What is left in
this milestone is the IDE work listed under #584 (W5b-W9), #516, #567-#569 and #575-#583, the canvas
viewport work (#690) and the remaining MCP tools (#396). The fold-hinge and safe-area overlay (#433)
has landed: the Canvas pane's **Overlay** toggle shades the hinge band, the insets and the cutouts the
running tree was laid out inside, drawn from `tessera_canvas_overlay` - a query over the session's own
`WindowMetrics`, so the band cannot disagree with the layout it explains (`tools/codegen/
canvas_overlay_report.*`, `designer/web/src/views/canvas-fold*.ts`; gates `canvas_overlay` ctest,
`preview_fold_overlay.mjs`, `preview_browser_fold_overlay.mjs`). The paint
family is complete: #617 closed with the `-webkit-mask*` alias family, after #942's filter colour
functions and #944's retained layers.

- [x] #164: P0: Emscripten preset, compiler in Wasm — IR byte-identical to native for
      `samples/parity-demo/Counter.tsx`. Evidence: `wasm-compiler` build preset (the Emscripten
      `wasm-webgpu` configure with a compiler-only target set), the CLI's Emscripten-only
      `-sNODERAWFS=1 -sENVIRONMENT=node` link options (`src/compiler/codegen/CMakeLists.txt`), the
      gate `scripts/ci/wasm_ir_parity.py` (IR plus generated C++, byte-for-byte), the `wasm-parity`
      job in `.github/workflows/webgpu.yml`, and `docs/design/compiler-wasm.md`. Both sides emit
      4542 bytes of IR with SHA-256 `fa9989b1...f52fa9`; three repeated runs reported
      `unique_digests=1`, and the four generated C++ files match byte-for-byte too.
- [x] #165: P1: diagnostics-only page on GitHub Pages — diagnostics match native. Live at
      https://thnak.github.io/Tessera/, deployed by CI from `main`; the parity gate is
      `scripts/ci/wasm_diagnostics_parity.py` and the format is
      `docs/specs/compiler-diagnostics-v1.md`.
- [x] #166: P2: evaluator (ADR-037) + scene + layout on the null RHI — snapshot equals native
      harness. The shared walk is `src/ui/automation/scene_snapshot.cpp` (the harness delegates
      to it), the gate is `scripts/ci/scene_snapshot_parity.py` (11 cases), and
      `docs/design/compiler-wasm.md` section 7 records it.
- [x] #167: P3: WebGPU canvas preview — the native half, the page and the device plumbing.
      `tools/codegen/{scene_prepare,scene_frame,canvas_report}.*`, a canvas `RenderTarget` over a
      host-owned `WGPUTextureView`, `designer/web/canvas.*`, and the `canvas-native-parity` job that
      renders the lavapipe reference. The **pixel comparison remains open**: it needs a browser+GPU
      CI dependency (an owner decision) and `tests/golden/canvas/` produced on the lavapipe lane,
      which `--write-goldens` refuses to create from any other device. #386 then fixed what the first
      browser run found: the device is handed over as Emscripten handles (`WebGPU.importJsDevice`),
      the frame is presented on the page canvas, a failed frame clears the canvas instead of
      showing black, and the WebGPU command list no longer casts a canvas target to the offscreen
      class. Text, pointer input and the pixel lane are the follow-ups below.
- [x] #168: P4: browser input into the evaluator, state kept across edits — a cell is carried
      when the component id, cell id and IR type all match (`tools/codegen/scene_state.cpp`),
      dispatch is the unmodified `ui::InputRouter`, and the gate is
      `scripts/ci/scene_input_parity.py`.
- [x] #169: P5: shareable links, sample gallery, theme/DPR/viewport toggles —
      `designer/web/{share,preview-state,gallery,studio,scene-input}.js`, the generated
      `designer/web/samples.json`, 18 + 9 + 7 page test cases, and the format in
      `docs/specs/designer-studio-v1.md` section 7.1 (share links, the gallery and `samples.json` since removed).
- [x] #170: P6: size and latency budgets with a two-sided ratchet —
      `scripts/check_preview_budget.py` + `tests/golden/perf/preview_budget.json`
      (download size enforced; the two engine-share latencies warn; the rest is #395).
- [x] #172: `tessera-mcp` stdio adapter, compile-only first — `tools/mcp/`, 11 tools with
      three implemented and eight declared-unimplemented, 7 ctest cases; the rest is #396.
- [x] #78: devtools: `#line` mapping to TSX (opt-in, `--line-directives`; now Debug-default through
      #1843) and an in-app compiler-error overlay. Hot reload is **blocked, not deferred**: ADR-040
      emits a header-only template, so there is nothing to swap; the seam that must exist first is
      written up in `docs/specs/devtools-protocol-v1.md` section 8.
- [x] #1843: developer experience: `#line` mapping is on by default in Debug builds (generated
      projects pass `--line-directives=$<IF:$<CONFIG:Debug>,on,off>`; Release stays off so goldens
      and generated bytes are unchanged) and executable node-creation statements map to their TSX
      element lines, so a breakpoint in `.tsx` lands in generated code. gdb and lldb pretty-printers
      (`tools/debug/tessera-gdb.py`, `tools/debug/tessera_lldb.py`) cover `Node`,
      `ComputedValue`/`ColorRgba`, `Observable<T>`, `StringMap`/`InlineList`, `stage::Handle`, ids,
      image types and strings/vectors, installed to `lib/debug/`; evidence: `codegen_line_map`,
      `codegen_line_directives_presets`, `debug_printers_gdb`, `docs/guides/debugging.md`.
- [x] #171: P7: studio slices (picker overlay, style inspector, `source.patch`, skins).
      **The picker overlay slice landed** (2026-11-18): `tessera_canvas_pick` answers what is under a
      point — the node's automation id, element kind and logical-pixel box — as a *query* that
      dispatches nothing and owes no frame, reusing `Node::hit_test_deep` rather than a second hit
      test; the page draws the outline and readout in a `pointer-events: none` overlay armed by a
      toggle in the Canvas pane. Evidence: `tools/codegen/scene_canvas_session.*`,
      `tools/codegen/canvas_report.*`, `tools/codegen/wasm_canvas_entry.cpp`,
      `designer/web/src/views/canvas-picker.ts`, ctest `scene_canvas_pick`,
      `docs/design/canvas-input-session.md` §5.1.
      **The skins slice landed** (2026-11-19): `designer-studio-v1.md` §5.2's manifest as data plus
      static art — seven bundled skins under `designer/web/public/skins/` (generic desktop Windows 11 /
      macOS / Linux, generic phone Android / iOS, generic tablet, generic foldable), all art original,
      no vendor device art — validated by `designer/web/src/views/skins.ts` (a typed
      `{ok:false, code:"TESSERA_STUDIO_SKIN"}` result, never a throw; a missing required field, an
      inset larger than the screen, a negative size or a hard-coded colour rejects the skin and it is
      not offered). The geometry contract of §5.1 is one derivation in
      `designer/web/src/views/skin-geometry.ts` (`size - bezel` is the viewer size, and the insets are
      the `safeAreas`), and the insets reach the **engine**, not only the picture: the new
      `tessera_canvas_set_safe_area` export fills `WindowMetrics::insets`/`cutouts` through
      `simulated_metrics()`, so `hal::resolve_safe_area()` pads a `SafeArea` by exactly what the
      manifest declared (`tools/codegen/scene_layout.*`, `scene_session.*`, `scene_canvas_session.*`,
      `wasm_canvas_safe_area.*`). Chrome is page-only HTML/CSS/SVG tinted from the theme tokens, and
      the Theme select now writes `<html data-theme>`, so a theme switch retints the frame and the
      canvas in one cascade (`designer/web/src/regions/SkinFrame.tsx`, `styles/skin.css`,
      `page-skins.ts`). Evidence: `scripts/ci/preview_skins.mjs` (36 checks: manifests, rejections,
      per-category viewer size, the three geometry modes, the retint rule), ctest
      `scene_skin_geometry`, `docs/design/studio-page.md` §1.1.
      **The style inspector slice landed** (2026-11-19): `tessera_canvas_style` answers
      `style.info` (`designer-protocol-v1.md` §9.1) for one node — the computed style, the matched
      rules highest-precedence-first with their origin, selector text, specificity and span, and the
      box — as a *query* that dispatches nothing and owes no frame, like the picker. The provenance
      it needs did not exist: `CompiledRule` now carries `selector`, `offset` and `source_path`,
      threaded from `PreparedItem` at prepare time, and `CompiledStyleSheet::matched_rules()` is the
      one list `add_to_cascade()` consumes, so a rule the inspector names is a rule the cascade used.
      `overridden` is the cascade's own `cascades_over()` answer, never source order. The blob format
      is **unchanged**: the two fields stay out of it, a blob-loaded rule prints its selector back
      (`src/ui/style/selector/selector_text.cpp`) and reports offset 0, and
      `compiled-stylesheet-v1.md` §5.1 records why. The page draws the panel in a page element beside
      the canvas, off by default and armed by an `Inspector` toggle, and it consumes the click it
      inspects (capture-phase `stopPropagation`) so the engine's pointer path never sees it.
      Evidence: `tools/codegen/scene_canvas_inspect.*`, `tools/codegen/canvas_report.*`,
      `tools/codegen/wasm_canvas_entry.cpp`, `designer/web/src/views/canvas-inspector.ts`, ctest
      `scene_canvas_style`, `docs/design/canvas-input-session.md` §5.2.
      **The `source.patch` slice landed** (2026-11-19), completing the issue: `tessera_canvas_patch`
      answers `source.patch` (`designer-protocol-v1.md` §10.2) for one node and destination — the
      minimal `TextEdit` list plus the base versions — as a *query* that writes nothing, because
      applying the edits and answering `source.patch.result` is the studio's project-IO path (§10.3)
      and is **not** wired here. The engine gap it closed: the IR's element `SourceSpan` was dropped
      by the build walk, so nothing could name the bytes a commit edits; it now travels in a
      **side table** (`SceneBuildResult::SceneNodeSource`, owned by `PreviewSession`, replaced on
      every rebuild) rather than as a `ui::Node` field, because `ui::Node` is a public header with an
      enforced `kNodeSizeBudget` and a span is a design-time fact no frame reads. Ranges come from
      the parsers, never from a text search: `inline` re-parses the component and uses
      `JsxAttribute::span`, `class` uses `style::parse_stylesheet`'s `Rule::offset`/
      `Declaration::offset`, `token` scans the theme asset's JSON for the string literal. `edits` is
      sorted by file and descending offset and non-overlapping; the property asserted is that
      applying in the given order equals splicing every range against the original offsets at once
      (not "any order", which is false when replacement lengths differ). Every range is checked
      against UTF-8 code point boundaries. The six spec reasons are exact, and no patch is produced
      for any of them. Narrower than §10.1 and reported as such: the override layer
      (`style.override.set`) is a later slice, so a commit day-one carried no declarations and
      answered `no_overrides`. **#536 landed it** (below). Evidence:
      `tools/codegen/scene_canvas_patch*.{hpp,cpp}`, `tools/codegen/scene_build*.{hpp,cpp}`,
      `tools/codegen/scene_session.*`, `tools/codegen/canvas_report.*`,
      `tools/codegen/wasm_canvas_entry.cpp`, `designer/web/src/views/canvas-inspector.ts`, ctest
      `scene_canvas_patch`, `docs/design/canvas-input-session.md` §5.3.
- [x] #536: studio: the style override layer (`style.override.set`/`clear`/`revert`, undo/redo) so
      `source.patch` is reachable — validated with the stylesheet engine the compiler uses, an
      invalid value answers `ok:false` with its `TESSERA_CSS_*` and leaves the node unchanged, and
      an override changes only that `NodeRef` (never another instance of the same component).
      A `token`-bound override makes a `token` commit succeed instead of `not_token_bound`; a commit
      whose re-evaluated IR disagrees with the committed values reports
      `TESSERA_DESIGNER_PATCH_MISMATCH`. Offsets in `source.patch` are real now (PRs #591 and the
      earlier override landing: `tools/codegen/scene_canvas_override.cpp`, `scene_override.*`,
      `wasm_canvas_override.cpp`, `designer/web/src/views/canvas-overrides.ts`, ctest
      `scene_canvas_override`, `scene_canvas_override_commit`). The page half was wired in PR #591
      (`#585`), which is also where the round trip is exercised
      (`scripts/ci/preview_browser_override_commit.mjs`).
- [x] #395: P6b: the latency budgets are `enforce` with a two-sided ratchet and every module the
      studio loads is weighed. Raw wall clock was not ratchetable (1.7x and 2.7x runner noise across
      eight Pages runs), so the pin is calibration-normalized: each probe times a fixed warmed
      integer workload alongside the compile and reports the ratio (1.04x spread idle and under
      contention, against 1.06x/1.08x raw). Evidence: `scripts/check_preview_budget.py`,
      `tests/golden/perf/preview_budget.json` (PR #438).
- [ ] #396: `tessera-mcp`: the last two unimplemented tools and the #350 spec decisions. Six of
      the eight declared tools have landed — `list_files` (#406), `set_viewport` (with the fold
      posture, #408), `snapshot`, `query_style`, `pick` and `apply_edits` (pending overlay,
      `write: true` behind the shared file policy; `mcp_apply_edits`, spec section 6) — all
      `implemented` in `tools/mcp/schema/tools.json`, over the same preview engine the studio uses.
      Remaining: `screenshot` (needs the native headless renderer / GPU decision, spec open question 4)
      and `run_script` (needs the harness document). The three spec decisions are settled:
      `TESSERA_MCP_*` is a row in `error-model-v1.md` §3, `tools.json` + `toolSurfaceVersion` ship
      (`tools/mcp/schema/tools.json`, reported by `initialize`, gated byte-for-byte by `mcp_tools`),
      and `open_project` reads nothing (section 8).
- [x] #406: `tessera-mcp`: project root from the agent's workdir (`roots/list`, else the working
      directory), `list_files` and folder-wide `diagnostics` / `get_ir`. Done: `tools/mcp/src/
      project_files.cpp` and `project_tools.cpp`, the shared file policy `src/schema/src/
      project_files.cpp` (also for the Wasm module), `cli::run` with `Options::query` and `base_dir`;
      tests `mcp_project`, `schema_project_files`; spec `docs/specs/mcp-server-v1.md`. #396 keeps the
      other tools.
- [x] #407: `tessera-mcp`: a `generate` tool for the C++ of the folder (ADR-040). Done: `run_generate_tool`
      in `tools/mcp/src/project_tools.cpp` over `cli::run` with `Options::dry_run` /
      `collect_generated`; test `mcp_project` (dry run, byte-identity with the CLI, developer class
      untouched, outDir and link refusals); spec `mcp-server-v1.md` section 4.
- [x] #408: studio: foldable simulation (hinge, fold posture, two-pane) on the Wasm viewer — the
      keyboard/host safe-area step moved into `ui::style::safe_area_style`, so the preview feeds a
      simulated fold through the *same* path the native app runs rather than a second one
      (`tools/codegen/scene_layout.*`, `tessera_canvas_set_safe_area`); evidence PR #429, ctest
      `scene_skin_geometry`. The hinge **band** as a page overlay is #433; the layout half ships.
- [x] #397: security: nested `:not()`/`:is()`/`:where()`/`:has()` overflowed the stack in the stylesheet
      compiler (found by the #198 review). Fixed: selector nesting is depth-bounded, so #390 and #391
      can feed user CSS to it.
- [x] #398: security: nested `@media`/`@layer`/`@container`/`@supports` overflowed the stack in
      `prepare_stylesheet`. Fixed, independently of #397.
- [x] #399: security: lowering was quadratic in source-line length (28 s for a legal 1 MiB line).
      Fixed: `SourceMap::locate` is logarithmic, so a 1 MiB line no longer freezes the viewer's thread.
- [x] #392: studio: merge the index, scene and canvas pages into one `index.html` (modules stay
      separate and lazy; the `scene.html`/`canvas.html` redirect stubs were later removed, so old
      links no longer resolve). Merged in PR #420; the stack conversion and the P6 budget re-record moved to ADR-054's
      slice (#422), which the studio items below and #391 now wait on.
- [x] #422: studio: convert the hosted page to React 19 + Vite (ADR-054). The four regions are
      components and the engine canvas is a childless ref'd leaf outside React's render cycle, so a
      preview crash loses the canvas and not the editor. `share.js`/`preview-state.js` stay pure ES
      modules (asserted from both sides, and the 19 share checks import them unbuilt). The budget was
      re-recorded from a measured decomposition: React's floor is +69,007 gzip over a control build
      and the page's own JS fell from 44,001 to 13,790, for a net +33,774. **Unblocked #387-#390,
      #395, #408 and #171.** Evidence: `designer/web/src/App.tsx`, `docs/design/studio-page.md`.
      The Pages lane caught a real defect the conversion could not: the sample-manifest generator
      still read the pre-Vite path, so `--check` looked for a file the build had just deleted.
- [x] #387: P3b: text in the canvas preview, font loaded as data — `CountingSink::draw_text` now
      forwards to the production `Batched2DSink` (HarfBuzz shaping + `TextRenderer`'s bounded glyph
      atlas), so the preview and the app cannot drift. The font is a **page asset**, never in the
      `.wasm`: `designer/web/public/fonts/IBMPlexSans-Latin.ttf` (OFL-1.1, with `OFL.txt`), fetched
      and handed in through `tessera_canvas_set_font` (`tools/codegen/wasm_canvas_font.*`,
      `designer/web/src/views/canvas-font.ts`). A failed fetch degrades to the box-only text and a
      named page state. Found by rendering, not by reading: layout and paint had disagreed (the
      stub measurer vs the real one) and both are now the same measurer. Evidence: PR #428,
      `tests/unit/scene_frame_text_tests.cpp`, `scripts/ci/scene_frame_canvas_font_probe.mjs`,
      `docs/specs/dependencies.md` (#280's font pack supersedes the single subset).
- [x] #388: P3c pointer input -- the **engine half** (`CanvasSceneSession` + the
      `tessera_canvas_pointer` export). `:hover`/`:active` come from the real style engine, not from
      JS writing a class: the router sets `Node::pseudo_state` and marks `Dirty::Style`, so
      `Button:hover` matches. One frame per change and **zero for a static scene**, proven over the
      null RHI and mutation-checked (forcing `needs_frame()` true fails both suites). The coordinate
      rule is the CSS-to-logical ratio, **never DPR**. Page wiring is #422's shell, which has landed;
      The page half landed in `designer/web/src/views/canvas-pointer.ts`, verified in a real browser
      (WebGPU, swiftshader): hover, press, click and leave through the style engine, one frame per
      change, none for a static scene. Keyboard focus landed with it (`canvas-keyboard.ts`,
      `tessera_canvas_key`): Tab/Shift+Tab, Enter/Space, `:focus-visible`, no keyboard trap, focus
      kept across the rebuild a click causes; resize and fold keep the app's state. Evidence: `tools/codegen/scene_canvas_session.*`,
      `docs/design/canvas-input-session.md`, `scripts/ci/preview_browser_canvas_pointer.mjs`.
- [x] #389: conditional and repeated children in the scene preview — both build instead of answering
      `TESSERA_SCENE_UNSUPPORTED`. No second evaluator: the condition is evaluated against the one
      `eval::Scope` the scene builder already seeds (carried cells, declared initializers, handler
      assignments), so a branch flips off real state, and a scripted click on `setCount(count + 1)`
      changes the painted branch. Evidence: PR #427, `scripts/ci/scene_snapshot_parity.py` (the two
      dynamic shapes are corpus cases).
- [x] #390: author stylesheet, `style` and `className` in the preview — a sheet is the author's when
      it is not empty and not whitespace/comment-only, and `preview_stylesheet()` is then never
      called; empty or comment-only falls back to the built-in sheet byte-for-byte. A sheet with one
      bad rule still counts as the author's, so an invalid declaration cannot resurrect the built-in
      style. The slice also fixed an unbounded `@supports` recursion #410 missed (20000 nested parens
      aborted the process on `main`). Evidence: PR #458.
- [x] #461: paint: an outer `box-shadow` is clipped to outside its own border box rather than painted
      inside it — `src/ui/paint/paint_shadow.cpp` (PR #488).
- [x] #462: animation: `box-shadow` transitions and keyframes interpolate the shadow list instead of
      snapping to the end value — PR #518.
- [x] #463: style: CSS isolation for components (`*.module.css` scoped class names) — spec, import
      form, scoping scan, lowering, codegen embed and preview landed across PRs #495, #497, #498 and
      #500, the gallery page is the worked example, `tests/unit/theme_scoping_tests.cpp` covers it.
- [x] #457: `background-image: linear-gradient()` from a stylesheet — PR #519.

## Added 2026-12-15 (ADR-140, TSX interpreter tier)

- [x] Tier mechanism and value model — [#1796](https://github.com/thnak/Tessera/issues/1796): `FrontEndOptions::tier`, `TESSERA_TIER_DYNAMIC_*`, IR `dynamicFeatures`, `unknown`/JSON/tuple evaluator values, narrowing and checked casts; specs `jsx-subset-v1-jsx.md` section 19 and `ir-v1.md` section 1; tests `interpreter_tier`, `ir_dynamic`, `ir_eval_dynamic`.
- [x] Function values, closures, dynamic and recursive components — [#1797](https://github.com/thnak/Tessera/issues/1797): `lambda`/`invoke`/`element`/`componentRef` IR, render props, callbacks through props, HOCs, functional state setters, dynamic components and children, recursive components with depth budgets, compiled-tier `TESSERA_JSX_SUBSET_FUNCTION_VALUE`; `dynamicFeatures` `function-value`/`dynamic-component`/`dynamic-element`/`recursive-component`; tests `interpreter_function_tests`.
- [x] Standard library — [#1798](https://github.com/thnak/Tessera/issues/1798): canonical `Call` names and validator allowlist, `stdlib` dynamic feature, pure/evaluator standard library (`Array`, `String`, `Math`, `Number`, `JSON`, `Object`), host-seamed `Date`/`Intl` and seeded `Math.random`, interpreted-tier object literals, dynamic reads, optional chaining, component destructuring, arrow/function parameter destructuring and inline-handler parameter patterns, template text and budget accounting; spec `interpreter-stdlib-v1.md`; tests `interpreter_stdlib_eval`, `interpreter_stdlib_host`, `interpreter_stdlib_tsx`. Remaining: multiple object spreads, array destructuring inside an inline handler, compiled-tier tier-code alignment.
- [x] Run-time CSS and unit imports — [#1799](https://github.com/thnak/Tessera/issues/1799): `CompileOptions::stylesheet` prepared by the existing engine at load and attached to the unit subtree (boundary for the untrusted profile), `GENUI_CSS_IMPORT_DENIED` / `GENUI_CSS_URL_DENIED` for a refused `@import` or external `url()`; host-staged `UnitSources` relative imports with `GENUI_IMPORT_CYCLE` / `GENUI_IMPORT_UNRESOLVED` / `GENUI_LIMIT_GRAPH_*` checked before lowering; SHA-256 compile-cache key over source, stylesheet and graph; dynamic `style={{ width: w }}` evaluated by the scene build so bounds move with state. Tests `genui_spike_css`, updated `genui_spike_gaps`; note `docs/design/genui-spike.md` section 10.1.
- [x] Compiled-component registry — [#1800](https://github.com/thnak/Tessera/issues/1800):
  build-generated name + package version -> typed prop description + factory for every linked
  `tessera-ui` component; the untrusted profile resolves imports through it with no package source
  parsed (`GENUI_COMPONENT_UNREGISTERED`/`GENUI_COMPONENT_DENIED`, no fallback); props convert once
  per update into `CompiledProps` value structs and callbacks re-enter the evaluator; tests
  `genui_spike_registry`; benchmark `genui_spike_bench registry` and note section 10.2.
- [ ] Trust profiles and hosts — [#1801](https://github.com/thnak/Tessera/issues/1801). Trust
  profiles landed (first slice): one fixed matrix in `genui_trust.*` (`policy_for`) read by compile,
  the stylesheet preparer and the instance; untrusted is the registry allow list with no package
  source, the strict budget ceiling and broker grants, trusted lowers package sources, follows the
  app's network policy and uses services by manifest type; a host can narrow a budget but never
  widen it, and service refusals carry `GENUI_SERVICE_*` codes; tests `genui_spike_trust`; note
  `docs/design/genui-spike.md` section 10.3. Debug-build hot reload also landed
  (`genui_hot_reload.*`, `TESSERA_GENUI_HOT_RELOAD`, test `genui_spike_hot_reload`): a changed
  source is re-lowered, state is kept across a text edit and reset across a hook-layout change, and
  release builds contain none of it. The other three hosts (GenUiHost, signed server widgets,
  plugin slots) remain.
- [x] Evaluator benchmark and bytecode threshold — [#1802](https://github.com/thnak/Tessera/issues/1802): `Evaluator::Budget` contract (steps, value bytes, depth) on by default; `genui_eval_bench` on the five-fixture reference corpus; numbers and threshold in ADR-140 section 5 evidence; tests `ir_eval_budget`, `genui_spike_limits`.
