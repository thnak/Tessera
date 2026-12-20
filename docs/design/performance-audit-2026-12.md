# Performance & Architecture Audit — 2026-12

Phase 0 deliverable of the Performance & Architecture Transformation Campaign
(campaign §13). Baseline commit `290880811` (2026-12-12). Six read-only audit
lanes, no code changed, no benchmarks run concurrently; every quantitative
claim below is either (a) re-verified against current `static_assert`s and
code at this commit, or (b) quoted from in-repo measurements with their date
and machine named. Anything else is marked SUSPECT and needs Phase 1/2
measurement before it justifies work.

## 0. Headline verdict

The framework has **already been through a major performance campaign**
(ADR-070 arena decision, ADR-085/088 style values, ADR-087/125 parking,
ADR-093 fusion deferral, ADR-096 the old engine fork, ADR-119 SIMD tiers, ADR-123 wide
parents) and the discipline is enforced by gates: 64-byte cache-line records
under compile-time asserts, a runtime `node_ledger_probe` with ratcheting
ceilings, per-frame allocation budgets, and a memory budget with 0% tolerance
on deterministic rows. Idle frames allocate **0** allocations on both lanes.

There is therefore no "fundamental redesign" slot left to fill on evidence.
The campaign's remaining value is:

1. finishing the known leftovers of the previous campaign (below, §7);
2. replacing stale numbers with a fresh, reproducible baseline (§4);
3. adding the benches that do not exist yet (chart, animation scaling,
   large-list churn, background services) so future work is measurable;
4. narrowing three whole-tree walks per presented frame (§2, R3) and the
   options-chart ingestion path (§3), the two places where cost is still
   linear in scene/data size by construction.

Explicit non-goals, each rejected on recorded measurement:

- **Fusion Node / logical-over-physical split** — measured at slice 0
  (`docs/design/perf-fusion-slice0.md`): hand-flattened upper bound was
  7–18% CPU on heavy probes, ~0% on scoped frames, below the #1298 ≥25% bar.
  ADR-093 deferred it. Do not rebuild.
- **Frame arena / PMR** — ADR-070 decided against PMR and deferred the arena
  because idle frames already allocate 0 and every remaining site outlives
  the frame. The arena's diagnostics fields were never wired (§5.3).
- **Node slab allocator** — two in-tree experiments failed this shape
  (RetainedNodePool chunks retained 117 MiB;
  `docs/design/performance-findings.md:556`). Reuse discipline (retained
  scratch, free lists, compaction, `heap_trim`) is the established answer.
- **Splitting `PaintOp` (112 B)** — the variant size is set by text/asset
  ops; boxing them would tax the most common op to subsidize fills.
- **Splitting `TextStyle` (64 B)** — all fields are read whole by
  measure+paint; the paint-only tail rides the same fetched line.

## 1. Fusion Node & physical node management (campaign §2.1)

There is no runtime Fusion Node. Codegen emits exactly one
`std::make_unique<Node>` per IR node (`src/compiler/codegen/src/nodes/emit_node.cpp:4-35`);
`NodeBuilder` does the same (`node_builder.hpp:29`). The real fan-out is
per-node side records: a style-tree view, a 448 B old engine node and a 384 B
retained-layout slot per realized node — 1,146 B fixed per realized node,
128 B for a plain node (`docs/design/node-footprint.md:273-282`).

Execution model that exists and is sound:

- `Node` core is exactly one 64 B cache line, zero padding, offset-pinned by
  `NodeLayoutCheck` static asserts (`node.cpp:111-136`). Identity is `NodeId`
  (caller-chosen, may repeat) + ABA-safe `serial()` (atomic counter, wraps
  skipping 0) (`node.hpp:121-127`).
- Everything else is a lazy 64 B slot behind `parts_` (decor, placement,
  scroll, metadata, scrollfx, clip), read from a shared static default when
  absent — reads never allocate (`node_parts.hpp:61-67`). `NodeIdentity`
  occupies 48 of its 64 B slot; the 16 B slack already hosts `touch_action`
  and `subtree_height` (#1696).
- Node access is single-threaded by design; global epochs are relaxed
  atomics — the right tool. Dirty propagation is O(depth) with early stop
  (`node.cpp:337-351`); clear is a single post-order pass (`node.cpp:385-417`).
- Scalability is proven, not argued: born-parked rows cap realized nodes at
  ~13.8% of 48,391 at 3,000 rows (`node-footprint.md:244-250`); wide parents
  (≥64 children) make dirty collect O(dirty) and hit-test O(log n + visible)
  (ADR-123); true virtualization has no node at all for unrealized items
  (`virtual_range.cpp:168-172`, pool cap 256).

Residual implementation costs (ranked in §7):

- **F2** Two allocations per plain node (core + parts block); first non-default
  slot write reallocates and moves the block (`node_parts.cpp:60-80`).
  Ledger: 1.44 block allocations/node, ~40 B/node available from adjacency
  (`node-footprint.md:159-161`).
- **F6** Two process-wide mutexes contradict the single-owner model: the
  wide table (`wide_table.cpp:14-32`, lock+hash per wide-parent visit per
  pass) and the structure journal (`structure_journal.cpp:63-69`, one lock
  per mutation; parking a 3,000-row body takes 3,000 locks).
- **F5** The paint-flag box-invalidation walk is unconditional to the root
  (`node.cpp:323-334`) — correct by construction; any early-stop needs an
  epoch proof first. `remove_child` stays O(width) by design (lists detach
  last-to-first; wide parents keep shift lists).

Traversal cost is chase-bound, measured 9.7–12.9 ns/node hot walk and
19.5–21 ns/node dirty collect+clear on a 12k-node scene
(`docs/design/cache-lines.md:127-133`). A contiguous node store would remove
the chase but breaks `unique_ptr` ownership, pooling and derived nodes; the
recorded benchmark tree sat in L2/LLC and showed parity, so no structural
rewrite is justified without a cold-tree measurement first.

## 2. CPU hotpaths (campaign §7)

Doc staleness first: `performance.md` §9 numbers are 2026-11-24/27 and were
superseded by the Dec-2026 fix sequence (cold ≈76 ms, steady one-text frame
≈0.14 ms, unculled paint ≈30 ms @12k nodes); `performance-findings.md` §4
still lists #1261 as open — it is **fixed in code** (`erase_all` batch,
commit `6a26b4b05`, cascade test 37.4 s → 1.6 s) and closed on GitHub.
`performance-cpu-benchmark.md` still cites the retired 1800 ms budgets.
All three docs need a refresh pass against Phase 1 baselines.

Ranked bottlenecks (impact × frequency):

| # | Bottleneck | Evidence | Status |
|---|---|---|---|
| R1 | Structural-change frames (filter/sort/search/page): O(changed rows) style-tree + layout-input + the old engine rebuild; +13–24 ms/2,000 rows @3,000 (`perf-scale-with-rows.md` §2) | `host_layout_gate.cpp:290-334` epoch gates; `layout_retained.cpp:107-267`; `frame_style_sync.cpp:93-107` three whole-tree walks on epoch mismatch | CONFIRMED direction; per-subsystem split SUSPECT until re-profiled |
| R2 | Cold first frame: old engine flex ≈73% of cold frame (55.5/75.8 ms @12k), ~3 µs/node | `layout_retained.cpp:374-376` single `YGNodeCalculateLayout` | CONFIRMED residual; ADR-085/088 and PGO not taken |
| R3 | Damage dependency walks ×3 per presented frame — filter, blend (#1694), glass — three structurally identical recursive walks (`damage_tracker.cpp:28-92`, called `frame_pipeline.cpp:371-378`), each inner-looping all damage rects | Zero when no effects (O(1) root-flag check); up to 3× walk cost on effect-heavy scenes | CONFIRMED duplication; fused walk or registry is low-risk. **Fixed (P4):** one union-pruned walk via `add_all_dependencies`, filter→blend→glass application order preserved so cross-kind chaining is unchanged |
| R4 | Paint cache-miss path: `paint_node_body` traversal + **fresh text-shadow parse per node per paint** (`paint_pass.cpp:365` → `paint_text_shadow.cpp:189-215`) while box shadows are derived-cached (`paint_shadow.cpp:229`) | Kill on text-shadow-heavy scenes; nil elsewhere | CONFIRMED asymmetry; cache `TextShadowList` like `BoxShadowList` |
| R5 | Sink glyph cache (`TextRequestCache`, `paint_sinks.cpp:36,108`) still indexes via `unordered_set<iterator>` — the design `TextMeasureCache` abandoned for a flat open-addressed table (`§3.4n`) | Per drawn run per recording paint; 2048-entry LRU thrashes to zero hits past capacity | CONFIRMED structural inferiority (#1260 residue) |
| R6 | Animation style-bridge does 7 string-keyed `find()` per node per whole-walk sync (`animation_style.cpp:24-70`); paint/layout/text already migrated to `PropertyId` | ~84k comparisons per 12k-node sync; est. 2–3% of cold frame | CONFIRMED; mechanical fix |
| R7 | `for_each_by_z` is O(distinct-z × children) for mixed-z sibling sets, both paint and hit-test (`z_order.hpp`) | Only wide mixed-z containers pay | CONFIRMED algorithm; frequency SUSPECT |
| R8 | `InputRouter::dispatch` calls `sync_focus_trap` + `refresh_state()` on every event (`input_dispatch.cpp:191`, `focus.cpp:188`) | Pointer-move storms on trap-bearing scenes worst-case | CONFIRMED structure; magnitude SUSPECT |

Issue verification against code (not docs): #1450 is partially fixed by
`ParkedRows` (#1453, ADR-095) — the "~20% alloc" figure is not re-verifiable
in-repo and the residual slope is O(changed-rows) rebuild, not recreation;
#1258 is mostly harvested (PropertyId migration done in paint/layout/text;
residual is `CascadeTable` `map<string,…>` + the animation bridge, R6);
#1259's box-walk half is fixed, sibling revisit survives only outside
the old engine's patch-14 conditions (no-wrap columns); #1260 is fixed except R5;
#1142's CPU half is fixed (window cull, 19–23 ms → 0.5 ms), the pacer half
has code but **no post-fix measurement** — Phase 1 must re-bench it.

Known monster functions, verified at this commit: `emit_expr` 456 lines
(compile-time only), `paint_node_body` 403 lines (grew with #1694),
`InputRouter::dispatch` 298 lines. All three are cohesive dispatchers, not
responsibility grab-bags; splitting is an I-cache/merge-conflict project,
not a measured win — except `paint_node_body`, whose phases (cull verdict,
cache replay, own emission, recursion) are separable.

Diagnostics gaps (confirmed): no production per-stage timers (style/layout/
damage/paint durations exist only in the benchmark binary);
`FrameBudgetRecorder` is instantiated only in a GPU test, never in `src/app`;
dependency-walk visits, sink shape hit/miss, and `TextMeasureCache` stats
never reach `ui::perf`; the allocation counter is opt-in (probe binary only).
Phase 2 profiling cannot be production-verified until stage timers land.

## 3. Chart, Flow, Animation, large-data gates (campaign §2.3)

**Chart has two ingestion engines with opposite scaling.**
The streaming path is exemplary: `ChartSeriesRing` fixed capacity, append is
allocation-free and noexcept (`chart_series.hpp:8,53,98,205`); decimation is
min/max per pixel column, output bounded by `2·(columns+2)`; `LineChartRaster`
re-rasterizes only changed column bands (`line_chart.cpp:164-230`). One
exception: `SparklineRaster::update` decimates the entire ring per change
(`sparkline.cpp:82-114`).

The options path (Bar/Line/Area/Scatter/Bubble/Polar/Sankey/Map) is O(N)
copy + validate + scene rebuild + O(W·H) raster **per change, including a
single-point append**: spec taken by value (`chart_update.cpp:19`),
`drop_front` memmoves all series (`chart_update.cpp:29-56`), `validate`
rescans all data (`chart_options.cpp:315`), `update()` fills the whole pixel
buffer with `result.full = true` (`options_chart.cpp:299,353-359`). At
stream rates total work is O(N²). There is no series-length cap (raster
16 MiB / heatmap 250k / treemap 100k caps exist per type), and windowing
(`chart_window.hpp`) is opt-in for zoom, not default on append. Guibench's
chart is 25 hand-built `View` bars — it exercises no chart cost at all.

**Flow** is block + `flex-wrap` over the old engine fork (`layout_style.cpp:347-351`).
Sync is incremental (signature-skip, `layout_retained.cpp:164-170`) but the
solve is all-or-nothing: any real change re-runs `YGNodeCalculateLayout`
(`layout_retained.cpp:374`). The named fix — fixed-size child must not
re-trigger the parent flex loop (ADR-096 fork patch) — is "Not attempted".
Settled scroll slope was +7.5 ms @3,000 rows from the flex loop
(`perf-scale-with-rows.md` §5; patch 14 later cut settled scroll 17.7 → 12.9 ms).
Text-cache cliff: >16,384 distinct runs → strict-LRU thrash, 10× layout cost
(issue #735, `layout_engine.hpp:296`).

**Animation** tick is O(active + settled) with fresh allocations per sample:
`remove_if`×`any_of` = O(F·E) (`runtime.cpp:131-165`), then **every** entry
and fill is sampled every frame including paused and held-filled ones
(`runtime.cpp:178-196`); each sample builds a `vector<Declaration>` of
strings (`keyframes.cpp:266`). Measured floor: one mover already costs
3 allocs/frame idle (`alloc_budget.json`, "tick still returns its samples by
value"). Control ops (`pause/stop/restart_target_*`) are O(E) scans
(`runtime.cpp:240-338`); no cap on simultaneous animations. Static scenes
correctly present zero frames (held fills don't keep the loop awake) — the
cost is only paid while anything animates, but then it is paid for all.

**Large-data gates are a patchwork, added per incident.** Present: scene
depth 512, style-tree depth 512, DirtyPass overflow → full fallback, damage
rect latch → full redraw, text cache 16,384 LRU, grid 1000×1000 clamp, chart
raster caps, virtual pool 256, ParkedRows `max(512, peak_live)`/256-pass age,
animation event reservation 256, layout-observer round clamp, completion
budget 64/tick. Missing: scene node-count cap, options-chart series-length
cap, animation-count cap, any per-frame work/deadline budget in
style/layout/paint. Overflow-to-full-fallback prioritizes correctness over
bounded latency — one frame can still restyle+relayout+repaint unboundedly.

**Lists (§1450):** explicit virtual (`VirtualRange`, pool 256) is O(window)
and proven (10,000-row dataset → 25 realized nodes). Auto-windowed eager
(ADR-087 Amdt 1) falls back to full realization on runtime conditions with
counted fallbacks. Plain eager keyed lists park removed rows (ADR-095) but
still pay O(n) key-hash + O(n) content-hash per sync even when unchanged;
content-hash memoization per item is the named next step. The flagship
benches deliberately disable windowing (`list1000` unvirtualized against
Qt's virtualized `ListView`; guibench `windowing="off"` by spec) — every
published comparison must label that asymmetry.

## 4. Benchmark inventory & Phase 1 gaps (campaign §6)

Deterministic coverage is deep and CI-pinned; wall-clock scaling coverage is
manual-only. Pinned in CI today: `tessera_benchmark` (12,000-node scene,
counters exact, times with ~6–20× headroom), `cpu_stage_profile`,
`held_animation_probe` (100 held fills don't dirty), `memory_sizes_probe` +
`memory_budget` gate, `alloc_per_frame` + `alloc_budget` ratchet (one
source of truth problem, §5.2), `node_ledger_probe`, `hook_cost_probe`.

Not pinned / not existing (Phase 1 deliverables):

1. Chart scaling (append/update at 1k/10k/100k points; ring decimation;
   sparkline full redraw).
2. Animation scaling (100/1,000 active + 1,000 held: allocs + time).
3. Large-list churn alloc bench (filter/search over 1k/10k rows,
   park-hit vs recreate — finally quantifies #1450).
4. Background-service throughput/latency (only an OFF-by-default dispatch
   microbench exists).
5. Timed pathological corpus (caps proven bounded in time, not just shape).
6. GPU frame-time budget (gated bench is null-RHI CPU only).
7. Stylesheet startup bench is `DISABLED` by default and enabled by no lane.
8. Trend storage — `cpu_benchmark` budgets are loose pass/fail; porting
   regressions between ratchet updates rely on CTest-log eyeballing.
9. Re-benches of stale claims: #1142 pacer half, `list1000` vs Qt on equal
   virtualization footing, doc numbers in `performance.md` §9.

## 5. Allocation architecture (campaign §10)

### 5.1 Landscape

System malloc everywhere; PMR count is zero (ADR-070 decided against it).
The one real CPU slab is the old engine's NodeArena (64 KB blocks, 2 MB
hugepage chunks, free-list). `RetainedNodePool` is a free-list of individual
384 B heap slots, not chunks — deliberately, after the chunk experiment
retained 117 MiB. GPU "arenas" are buffers (Vertex/Shape/path), memory via
VMA. `GestureArena`/`DocArena` are name collisions only.

### 5.2 Budget machinery disagrees with itself

The effective ratchet is `alloc_budget.json` + `check_alloc_budget.py`
(GCC paint-dirty 9, scrolling-list 5, animated 3). But the CTest binary also
asserts **stale hardcoded rows** (`alloc_per_frame_tests.cpp:337-356`:
paint-dirty 57, layout-dirty 202) — a regression to 57 allocs/frame passes
the fast CTest and fails only the lane gate, and CI logs print the stale
budget next to the actual. (The brief's claim that #1691 "raised" budgets is
inverted: #1691 fixed code — `TextLayoutCache` ownership moved into
`FramePipeline` — to get back under the ceiling.) Also unmeasured by the
budget scenes: real Batched2D sink scratch, HarfBuzz shaping, glyph
raster/atlas growth, image decode, cold first frame, multi-animation.
The three scenes use stub text metrics and a no-op sink, so text-paint
allocation terms are systematically undercounted.

### 5.3 Unwired diagnostics

`FrameDiagnosticsSample::allocations / allocation_bytes /
arena_high_water_bytes` have **no producer anywhere** — spec
`memory-model-v1.md` §11 claims the high-water is "measured, not assumed";
in code it is assumed-zero. Same class of gap as R3 counters (§2).

### 5.4 Ranked remaining allocation sites (steady/change frames)

Idle frames allocate 0 on both lanes (ADR-070 measured). Everything below
is change-frame cost, ranked by expected reduction:

| # | Site | Evidence | Fix shape |
|---|---|---|---|
| F1 | Paint text: ≥5 call sites build fresh `TextLayout` by value per repaint (no-wrap fast path, decoration, spans, field geometry, list markers) while the wrap path is cached (#1691) | `paint_text.cpp:135,191`, `paint_text_decoration.cpp:48`, `paint_text_spans.cpp:184`, `text_field_geometry.cpp:79,97`, `paint_list_marker.cpp:200,233`; cache already supports the key shape (`max_lines=0`) | Route all sites through `TextLayoutCache` or retained scratch; −1…−3 allocs per painted text node per repaint |
| F2 | Animation tick returns samples by value; per-tick declaration strings (`runtime.hpp:118-123`, `runtime.cpp` `sample_entry`); interpolated values exceed SSO | animated/idle = 3 allocs/frame for one mover | `tick_into(retained)` mirroring `SpringRuntime::targets_into` (already proven in-tree, `frame_pipeline.cpp:220-223`) → animated/idle 3→0 |
| F3 | Small-list temporaries by value: `RedrawPlan` scissors (cap 8, still heap), `split_commas` results, `matched_rules()` output per restyled node | `redraw_plan.hpp:14,19`, `text_util.hpp:108`, `compiled_stylesheet.cpp:362` | Inline array + overflow (GestureArena precedent); `*_into()` overloads |
| F4 | Cascade cold path: `Entries = vector<pair<string,string>>`, `normalize_property` copies+lowercases per declaration and per lookup; longhand names >15 chars exceed SSO | `cascade.hpp:141`, `cascade.cpp:155-175`; mitigated by interner/defaults/derived caches | Key by `PropertyId`/`Symbol` (#701 follow-up ADR-070 deferred); large cold-frame win, zero steady-frame effect, high risk — own slice |

Fragmentation is currently not the binding cost (steady frames allocate 0,
bins stable); mitigations that exist (the old engine compaction, bounded free lists,
`heap_trim`, LRU byte budgets) are the right shape. No generic small-vector
type is justified — the two known customers are F3(a)/(c). `shared_ptr`
refcount traffic on `ComputedStyle` copies is correctness-first sharing;
`has_identity()` exists but adoption is partial (3 sites left) — measure
with `perf` before touching (§2 R6-adjacent).

## 6. Object sizes & module architecture (campaign §2.2, §9)

### 6.1 The 64-byte discipline holds; waste is localized

Gated at 64 B (compile-time assert + ledger ceiling): `Node`, all
`NodeParts` slots, `TextStyle`, `Vertex2D`, `ClipRecord`, `A11yNode`,
`ComputedStyle` (16 B handle), `StyleNode`/`StyleLinks`, `PaintData` core +
text block, all retained groups, all the old engine groups, stylesheet
`Rule`/`MediaQuery`/`Theme*`, GPU records. Mechanism:
`TESSERA_CACHE_LINE_GROUP` turns growth into a build error at the header.

Ledger-capped over-line records (cannot grow, by design): `RetainedAux`
320 (aggregate), `PaintDataRareBlock` 256, `TextDecoration` 128,
`LinearGradient` 192, `PaintCacheSignature` 272, `SlotTable` 232,
`BackgroundLayerList` 1672, `InputEvent` 320, `WindowMetrics` ≤384,
`PaintOp` 112. Per-node totals: every node 314 B fixed; realized +832 B
(the old engine 448 + retained 384) = 1,146 B (`node_ledger_probe.cpp:106-131`).

Ranked reclaimable waste:

| # | Type | Waste | Fix |
|---|---|---|---|
| O1 | `PaintDataRareBlock` 256 B, ~144 B useful — member-level `alignas(64)` forces offsets 0/64/192 (`paint_data.hpp:282-296`) | ~112 B (44%) per rare-payload node | Drop member `alignas`, keep natural alignment → ~144 B; one-line-class, low risk |
| O2 | `BackgroundLayerList` 1672 B: mask paths re-parse CSS per node per frame bypassing `BackgroundLayerCache` (`paint_gradient.cpp:379`, `paint_properties.cpp:305`); parse returns by value (1672 B copy); stack `optional` zeroed per payload-gradient paint | Full CSS parse/frame on mask paths + 1.6 KB churn | Route mask parses through the cache; out-parameter parse. SoA not justified (cache bounds residency to 64 entries) |
| O3 | `GradientPayload` ~712 B: inline 32-stop array (640 B) while grammar caps at 8 (`paint_sink.hpp:96-229`, `gradient.hpp:32`) | ~480 B/entry, charged in both paint-cache byte budgets | 8 inline stops + heap overflow for expanded repeating ramps inside the existing side-table entry |
| O4 | `PaintCacheSignature` 272 B passed by value, heap-boxed per entry, fully compared per lookup; cold tail ~150 B (glass, image selection, flags) (`paint_cache_signature.hpp:15-80`) | ~150 B × ≤768 entries; hot compare touches one line if split | HotKey ≤128 B by value + cold pointer allocated only when non-default; compare order hot→cold is semantics-preserving |
| O5 | Style tree `SlotTable`: `parent_` is `size_t` (8 B/slot for <2³² slots), per-slot `children_` vector duplicates `StyleLinks::children` (`slot_table.hpp:19-80`) | −4 B/slot, −24 B/slot handles; ledger measured 44 B/node heap slope vs 17 predicted | `uint32_t` parent; flat CSR children with one owner |
| O6 | `AriaTable`/`InlineStyleTable` 520 B fixed arrays for 1–3 borrowed pairs (`node_metadata.hpp:200-207`) | ~450 B cold tail per allocation; inline styles are pervasive in generated components | Intern name as `Symbol` (32→24 B/entry, 520→392 B); optionally exact-size growth |
| O7 | Retained cold groups (`RetainedText` 48/64, `RetainedStyle`, `RetainedLists` empty for every leaf) (`layout_retained_groups.hpp`) | 192 B per realized leaf at peak | Separate chunked slabs keyed by 32-bit index in core (ledger decision 2); the old engine groups must **not** be split (arena `n + k·stride` addressing) |
| O8 | `InputEvent` 320 B: 256 B text array in every one of 256 queue slots (~80 KB/window), memcpy'd per push/pop (pointer moves carry empty text) | 80 KB fixed/window | SoA queue + sparse text side-array — only under mobile/QoS pressure; ranked last |

Gates absent (test/probe-only or nothing): `BackgroundLayerList`/
`GradientValue` sizes, `GradientDraw` family, `PaintCacheSignature`,
`AriaTable`/`InlineStyleTable`/`BindingTable`, a11y `Payload`, Stage
`Mat34`/`Aabb`. Promote to header asserts when those types are next touched.
`memory_budget.json` prose is stale in places (cites pre-split sizes) while
its budget fields match code — refresh on next re-pin. Apple Silicon note:
sharing line is 128 B there but groups stay 64 B — knowingly under-applied,
documented, accepted on x86 measurement.

### 6.2 Source/module architecture

File-size discipline works: of 2,811 `.cpp/.hpp` files (424,942 lines), only
8 exceed 500 (7 grandfathered in a ratchet baseline, 1 exempt-generated);
381 sit in the 300–500 band and 36 are at 494–500, dominated by the codegen
emitter family (90 `emit_*.cpp`, 22,785 lines). The cap pushed complexity
into functions instead (§2): `emit_expr` 457, `paint_node_body` 404,
`InputRouter::dispatch` 299 lines. Worst files: `platform/linux/window.cpp`
757 (cohesive, IME/pump extractable), `vulkan_command_list.cpp` 636
(`blit_target` separable), `vulkan_internal.hpp` 595 (god-internal header
pulling volk+VMA into every Vulkan TU), `module_lowering.cpp` 537 (mixed
orchestrator), `testing/test_app.hpp` 501 (29 includes, 215-header fan-out).

Dependency coupling has **zero mutual-include pairs** among public headers.
Fan-in concentrates in genuine hubs (`node.hpp` 669 includes, mitigated by
`node_fwd.hpp`) and conveniences (`test_app.hpp`, `frame_pipeline.hpp` 24
includes). Over-inclusion (`<algorithm>`/`<mutex>` in public headers) is
unguarded — an include-count budget next to the self-containment check is
the cheap fix. Build structure is sound: 124 fine-grained targets, no unity
builds, no LTO; PCH measured −16…−33% and is the right lever over unity.
Template surface is not the build cost (std types dominate instantiation,
per `build-time-analysis.md`).

## 7. SIMD & platform matrix (campaign §4, §3)

ADR-119 tier infrastructure is complete; exactly **one** kernel consumes it
(image downscale, x86: SSE2/AVX2/AVX-512 via `target` attributes, all 30
`_mm*` lines in the tree). NEON and Wasm SIMD128 tiers are reserved names
with zero kernels. There are **no `-march`/`-mtune`/`/arch:` flags anywhere**
— everything else compiles to the x86-64 SSE2 baseline, so auto-vectorization
is whatever `-O2` does at baseline ISA.

Vectorizable-shape loops (all in `src/rendering/software/` — the CPU
golden/test twin, **not** the production path; production compositing is GPU):

- `cpu_layer.cpp` composite/mask loops: blocked by per-channel
  `std::round`/`lround` + division by 255. Integerizing (multiply-shift)
  makes them manual-SIMD-ready.
- `cpu_blend.cpp` (from #1694): `blend_pixels` switches on mode **per pixel**
  plus `sqrt` in SoftLight — hoist mode specialization out of the pixel loop
  (template per mode) first; separable modes then vectorize, non-separable
  (Hue/Sat/Color/Luminosity) stay scalar.
- `cpu_canvas.cpp` `blend_coverage`: `(s*a + d*(255-a) + 127)/255` — classic
  multiply-shift substitution.
- SPECULATIVE (need `-fopt-info-vec` evidence): `blit_texture` (per-pixel
  64-bit div/mod), `fill_rect` (per-pixel function call), chart polar
  (`sin/cos` recurrence), path flatten (data-dependent). Layout/tree walks
  and per-animation sampling are pointer-chasing/scalar by architecture —
  correctly not vectorized.

Scoping consequence: speeding the software rasterizers speeds golden
generation and headless CI, not shipped frames. The only production-path
SIMD win available today is the downscale kernel (done on x86).

**Platform validation reality** (12 workflows): Linux x86-64 gating, Windows
x86-64 gating, macOS arm64 **nightly-only**, iOS arm64-sim nightly, Android
builds arm64-v8a but **tests on x86_64 emulator — the ARM binary executes
nowhere in CI** except macOS arm64 host builds. No Linux/Windows ARM64, BSD
or RISC-V lane exists. This must be stated verbatim in the validation
matrix; a NEON kernel added without a runner that executes it would ship
unverified miscompiles to real devices. Local machine for Phase 1/2 is
Linux x86-64 (Xeon E5-2680 v4, AVX2, no AVX-512); `perf_event_paranoid=4`
(SYS mode needs the documented workaround or `sudo perf`).

## 8. Prioritized backlog (campaign §11/§14)

Ordered by expected impact × frequency ÷ risk. Each row names its evidence
gate — the measurement that must exist before the change starts.

| # | Work | Phase | Evidence gate | Expected impact | Risk |
|---|---|---|---|---|---|
| P1 | Prod stage timers + counter wiring (§2 diagnostics, §5.3): style/layout/damage/paint durations in `FramePipeline`, `FrameBudgetRecorder` in `WindowHost`, dependency-walk/shape-cache/TextMeasureCache counters into `ui::perf` | 1 | none — prerequisite for all measurement | Makes every later claim verifiable in prod-shape binaries | Low |
| P2 | Re-baseline: re-run `tessera_benchmark`, guibench 12 scenarios, `list1000` (label virtualization asymmetry), #1142 pacer probe; refresh `performance.md` §9 + findings §4; annotate #1450/#1258/#1142 with fresh evidence | 1 | P1 optional | Retires stale-number risk that already misled this audit twice | Low |
| P3 | Animation scratch: `tick_into` retained buffers (F2) + skip re-sampling paused/held entries + id→entry index; pinned scaling bench 10/100/1000 active + 1000 held | 3 | P2 bench exists first | animated/idle 3→0 allocs; tick O(active) not O(all) | Medium (callback-safe ordering) |
| P4 | Damage dependency fusion (R3): one walk or registry replacing filter+blend+glass walks; delete dead `DamageTracker::prune_removed` or wire it | 3 | P1 counters show walk visits | Up to 3× walk saving on effect-heavy scenes | Low–medium — **done**: `DamageTracker::add_all_dependencies` walks the union-pruned tree once (filter→blend→glass phases preserved, no accumulator snapshot); `prune_removed` deleted (had only a test caller). Measured `dependency_walk_visits`: pipeline scene 6→4, nested chain 9→3 (commit body has the numbers) |
| P5 | Options-chart incremental path (§3): in-place append with dirty-range tracking, running min/max extent, banded sub-raster; default decimation when points ≫ columns; pinned chart bench | 3 | P2 chart bench quantifies current O(N+W·H) | Streaming append O(N+W·H) → O(1) amortized + band | Medium (tween keys, golden bit-exactness) |
| P6 | Text-paint cache completeness (F1): route remaining 5 sites through `TextLayoutCache`; sink `FlatIndex` port (R5); text-shadow derived cache (R4) | 3 | HarfBuzz-backed probe row (budget scenes undercount today) | −1…−3 allocs/painted text node/repaint; sink shape chase removed | Low–medium (cache-key truncation correctness) |
| P7 | `allocate` small wins: `RedrawPlan` inline scissors, `matched_rules_into`, `split_commas` scratch (F3); delete stale hardcoded budget rows, single source of truth (F3/§5.2) | 1–3 | `frame_alloc_probe --sites` re-run | −1 per damaged frame / restyled node; budget honesty | Low |
| P8 | Object-layout quick wins: O1 RareBlock alignas drop; O2 mask-parse cache routing + out-param; then thread-local wide table/journal + park batching (F6); then adjacent core+identity allocation A/B (F2) | 4 | `node_ledger` + guibench hover/filter A/B per item | −112 B/rare node; parse removed/frame; −1 alloc/node | Low (O1/O2) → medium (F6/F2) |
| P9 | the old engine fork: extend patch-14 clean-child skip to row direction (R1/R2); fixed-basis child early-out (§3 Flow) | 3 | Randomized-edit equivalence tests (patch-14 precedent) | Filter/scroll slopes are the visible residue | High (fork divergence, bit-identical requirement) |
| P10 | `PaintCacheSignature` hot/cold split (O4); `GradientPayload` stop shrink (O3); `SlotTable` parent `uint32_t` + CSR children (O5); aria/inline name interning (O6); retained cold-slab split (O7) | 4 | `node_ledger` re-pin per item; golden bit-exactness | −150 B/cache entry; −480 B/gradient entry; −192 B/realized leaf | Medium each; do one at a time |
| P11 | SIMD: integerize software composite loops (multiply-shift), hoist blend-mode specialization; `-fopt-info-vec` report committed; NEON downscale twin **only** with a CI runner that executes ARM64 | 5 | Vectorization report + byte-identical goldens; macOS arm64 lane for NEON | Golden/CI raster speed; NEON parity on ARM | Medium; NEON blocked on validation lane |
| P12 | Background services (campaign §6): pinned throughput/latency bench (completion queue, DataStore, wake latency under UI load); then contention/false-sharing fixes from evidence | 6 | P2-style bench first — nothing measured today | UI responsiveness under load becomes a number | Unknown until measured |
| P13 | Frame work budget seam (§3 gates): per-tick restyle/layout node budget with remainder queued (UpdateScheduler pattern), caps+diagnostics for nodes/animations/chart points | 3 | P1 timers to size budgets | Worst-case frame bounded/degradable | Medium (settle-loop interaction) |
| P14 | Cascade `PropertyId`/`Symbol` keying (F4) — the deferred #701 follow-up — **closed as a documented no-op (2026-12-12, measured stop)**. Baseline fences (`build/release`, gcc): `cold_path_probe` cold_first_frame 168987 allocs / 27995106 B, theme_switch 41019 / 8458556 B; `tessera_stylesheet_benchmark` parse prepare 6570 / 3237983 B (blob-path), resolve (shared) 1707 / 232948 B; `cascade` unit test 0.69 s wall. Attribution on the two cold windows (per-site backtrace counting, mirroring `cold_path_probe`'s scene/sheet exactly): allocations whose chain passes through `CascadeTable::add*` are 23 allocs / 2834 B in **both** windows (0.01% cold, 0.06% theme_switch); the most generous F4 bound (cascade add, or a `ComputedStyle` string writer, or an `_Rb_tree` node under a style caller) is 44 allocs / 6061 B cold (0.03% / 0.02%) and 399 / 26983 B theme_switch (0.97% / 0.32%) — about two orders of magnitude under the 10% stop bar. Why: `MatchedStyleMemo` (parent identity + matched-rule list) folds the 12001 nodes onto a handful of distinct computed styles, so a full restyle runs `CascadeTable::add` only for the distinct prototypes (~3 builds here); the interner, `StyleDefaults` deltas and derived caches then share the results. The string-keyed `Entries`/`CascadeTable` shape is therefore not a cold-path cost driver today; the remaining cold cost is scene capture (`SceneStyleTree::build_node`/`add_slot`), text measurement and the old engine. No refactor landed; fences untouched. Reopen only if a memo-less path (per-node distinct cascades at scale, e.g. thousands of inline styles) shows the same split above the bar. | 4 | Cold-frame `frame_alloc_probe --sites` split | Large cold/class-toggle win; zero steady effect | High; own slice, interner equality contract |
| P16 | `calc()`/`min()`/`max()`/`clamp()` for layout lengths: today `parse_length` (`layout_length.cpp:33`) has no math-function path — `width: calc(100% - 20px)` parses as an unknown unit and becomes invalid (`Length{}`), even though a full evaluator exists (`math_function.cpp`: type-checked `+ - * /`, nested `min/max/clamp`, depth-capped, CSS whitespace rules) wired only into filters and relative colours. It also knows only `px` lengths (no `em/rem/vw/cqw` operands). Work: fold math functions at computed-value time (after `var()` substitution, where viewport/container/font context is available — the same place `ComputedValue` currently returns nullopt = "a relative unit is a hole"), or teach `parse_length` to call the evaluator with the `LayoutViewport`. Acceptance: layout goldens for calc lengths bit-identical vs hand-computed expectations; `calc(1rem + 10px)`, `calc(100% - 2em)`, nested `clamp()` cases; cold-path fence unchanged (folding at computed-value time must not move cold allocs beyond tolerance without justification) | 3 | Probe first: count `calc(` occurrences in the benchmark/gallery scenes (0 expected — this is a feature gap, not a perf regression) | Feature completeness (not speed); unblocks spec-required length math | Medium (context plumbing into computed-value time; mixed %/length types must stay symbolic until layout, like `Length::Percent`) |
| P17 | Arbitrary-value class preprocessing (Tailwind interop): today `w-[137px]`, `bg-[#1a2b3c]`, `grid-cols-[1fr_2fr]` in `className` are not valid identifiers and have no static rule — the compiler warns unknown-class and drops them. Add a preprocessing step (in `tessera_codegen` lowering or a `--emit-css` companion) that scans class strings for `utility-[value]` shapes, decodes Tailwind's escape conventions (`_` = space, `\[`/`\]`/`\:` escapes, commas kept), maps the utility prefix through a small built-in table (`w/h/min-w/max-w` OK `p/m/gap` OK `bg/text` OK `grid-cols/rows` OK `leading/tracking` OK ...) to a longhand, validates the value with the engine's own property validator, and appends a generated static rule to the project stylesheet (or an internal generated sheet) keyed by the escaped class name. Out of scope: arbitrary variants (`data-[...]:`, `aria-[...]:`), `@apply`, dynamic class construction (ADR-113 custom-property pattern remains the answer). Acceptance: a Tailwind-flavoured fixture component using arbitrary values compiles with zero unknown-class warnings; generated rules are byte-identical to hand-written equivalents; goldens bit-identical; `calc()` inside arbitrary values works only after P16. Probe first: grep the gallery/showcase samples for `[` in className strings (expected 0 — this is an interop feature, not a regression fix) | 3 (compiler) | Number of arbitrary shapes in a representative Tailwind fixture the user supplies (target ≥95% of the top-100 utility prefixes) | Interop completeness; the single biggest gap for Tailwind-trained developers | Medium (escape decoding must mirror Tailwind exactly or classes silently mismatch; value validation must reuse the engine validator, never a second grammar) |
| P18 | Foreign render surface — **`Canvas` seam** (library-owned drawing inside the tree, e.g. an embedded Rive runtime for a show-off/portfolio page like landonorris.com): today there is no node whose painting is owned by an external runtime — `PaintSink` is frame-global, `CustomElement` is a manifest-declared node, and `draw_texture` exists only as sink-level plumbing. Add a `Canvas` intrinsic: layout treats it as a box (intrinsic ratio or width/height), paint calls a borrowed callback owned by the embedding library, pointer/key events forward through the existing input system, and repaint requests flow through normal dirty/damage. The seam, not any one library, is the deliverable — Rive itself stays an application-level dependency choice (MIT; the embedding app links it), never a bundled engine component. Two modes: (a) library draws vector/text commands into the sink (Rive's CPU renderer emits its own path/texture command stream, which the host forwards command-by-command into Tessera's `PaintSink`; GPU upload stays Tessera's), (b) library owns a GPU texture (Rive's GPU renderers draw into a caller-provided surface) and Tessera composites it via `draw_texture` (RHI sampled-target path, 1.27). The library owns its resource lifetime; Tessera guarantees paint order, clipping to bounds, and damage on dirty. Acceptance: a gallery fixture page in the landonorris.com shape — hero header, scroll sections (sticky, `aspect-ratio`, `clip-path`, `mask-image` all already supported), with at least one self-drawing animated foreign surface — renders with bit-identical goldens for the static parts and a live, time-advanced surface driven by the manual clock (deterministic in tests). Scroll-driven animation (`animation-timeline`, spec "later") is the known missing engine feature behind that class of page and should be scoped alongside it, not faked with custom-property plumbing | 3 (engine+paint) | A fixture page hash-identical in structure to the reference site's static parts; one external runtime linked unmodified in mode (a) | Interop completeness for show-off/marketing pages; the difference between "framework for apps" and "framework that can host anything" | Medium (callback lifetime vs node destruction, texture ownership across resize, input forwarding conformance; no foreign-runtime rewrite required or wanted) |
| P19 | Scroll-driven animations (`animation-timeline: scroll()/view()`, spec status "later" in stylesheet-v1.md Animations row and scroll-and-gestures-v1.md:250): today scrubbing an effect to scroll position requires hand-plumbing progress through custom properties (ADR-113 pattern). The infrastructure exists to do this properly: `AnimationRuntime` already ticks on the simulation clock with fills and a shared `tick_into` scratch (P3), the loop bridge wakes the pipeline per frame while anything animates, and scroll containers publish offset epochs. Work: (1) scroll timelines as first-class time sources in the runtime — a `ScrollTimeline` bound to a scroll container node, progress = offset/extent clamped [0,1] (view() adds entry/exit phase ranges per spec); (2) keyframe sampling driven by timeline progress instead of wall dt, reusing the existing per-entry cached sample path so a scrub tick stays 0-alloc (P3 invariant — a scroll storm is exactly where allocation would hide); (3) `animation-timeline` longhand parsing + validation in the registry, style-bridge start paths honouring it; (4) wake discipline: a scroll-driven animation must keep the loop awake only while the scroll offset actually changes (the pacer already idles at zero when nothing moves — preserve that). Acceptance: gallery fixture replicating the landonorris.com scroll-scrubbed hero (signature/reef-style progress) with deterministic ManualClock tests: same scroll offsets → bit-identical sampled values cold vs incremental; 60fps-worth of scroll ticks at 0 allocs/tick (`animation_scale_probe` row or a sibling row pinned); scroll-driven + time-driven animations compose per CSS spec (later timeline wins where both apply — document the subset honestly). Probe first: existing scroll progress plumbing via custom properties in samples (count sites) to size the migration | 3 (animation+style) | Spec examples from stylesheet-v1.md scroll-driven row; landonorris-class fixture in gallery | Feature completeness — the single missing engine feature behind the entire class of modern marketing/show-off pages; removes hand-rolled progress plumbing from every such app | Medium-high (timeline progress interacts with pause/play state, fill modes, and the style-bridge start detection; scrubbing backwards through iteration boundaries must match spec exactly) |
| P20 | 3D model viewer (glTF static models in the 2D scene) — **sequenced AFTER P18**: design is complete and decided (ADR-099 + docs/design/viewer3d.md; slice 0 camera math landed, `include/tessera/ui/viewer3d/camera.hpp`); remaining work is slices 1+ (cgltf loader vendored in third_party with the pinned SHA per dependencies.md, gltf_validate layer with section-9 limits, Model/items, RHI 3D extension: depth target + MSAA resolve + storage-buffer materials + texture array, Viewer3DSurface/Host following chart_surface_host pattern, orbit camera + picking). A Blender scene reaches Tessera as exported `.glb` (V1 static meshes, PBR-lite, no animation/skinning/IBL/shadows). There is no three.js replacement and none is planned: no general 3D scene graph, no shader-material authoring surface for apps, no physics/loading ecosystem — the viewer is a *display surface for one model inside a 2D UI*, and the existing Tier-0 Stage projection (`src/stage/tier0_raster.cpp`, painter's algorithm) remains the CPU fallback, not a migration base. Sequencing rationale (user decision 2026-12-12): the Canvas seam (P18) unblocks the Norris-class show-off page first — embedded 2D runtimes (Rive in mode (a)) are the nearer-term interop win; viewer3d follows as the second surface pattern, reusing the same host/tick/dirty discipline the seam establishes. Acceptance per viewer3d.md slices; goldens on lavapipe; load budget (background parse, sliced upload) re-measured into preview_budget.json | 3 (loader+RHI+paint) | A .glb fixture exported from Blender (one static PBR-lite model) in the gallery | Capability completeness: product/config viewers, model inspection inside tools | Medium-high (new RHI surface: depth+MSAA targets, hostile-file validation, device-loss recovery re-load) |
| P15 | Module splits: `paint_node_body` phases, `vulkan_internal.hpp` include split, `test_app.hpp` split, window IME/pump extraction; include-count budget for public headers | 7 | Existing gates (self-containment, source-size ratchet) | Compile-time and merge-conflict reduction, not frame time | Low |

Explicitly **not** scheduled: Fusion Node (measured below bar), frame arena
(ADR-070; revisit only if P7/F1–F3 leave a per-frame residue, and then
benchmark platform allocator → mimalloc `LD_PRELOAD` A/B → arena prototype,
in that order), node slab (two failed in-tree experiments), `TextStyle`
split (reads whole), `PaintOp` boxing (taxes text hot path), the old engine group
splitting (breaks arena addressing), generic small-vector (two scoped
customers only, F3).

## 9. Limitations of this audit

- Read-only source audit at `290880811`; no builds, profilers, or benchmarks
  were run by the audit lanes (parallel measurement would corrupt numbers).
  Sizes marked ~ are arithmetic from member types or file comments; exact
  values need `node_ledger_probe` / `memory_sizes_probe` on a Release build.
- Heap slopes (156 B/node parts, 44 B/node style tree, 641 B/node at 3,000
  rows) are from `docs/design/node-footprint.md`'s 2026-12-10 guibench
  snapshot, not re-measured; they size the ranking, not exact savings.
- Copy-frequency and call-site counts are textual, not profiled; R7/R8/P12
  magnitudes are SUSPECT until Phase 1/2 evidence exists.
- Issue states were verified on GitHub at audit time (#1261 CLOSED,
  #1450/#1258/#1142 OPEN); annotations with fresh evidence are P2.
- 100k-node figures are linear extrapolations of measured slopes; cache/TLB
  behaviour at that scale is nonlinear and unmeasured.
- Windows/Android/macOS behaviour is asserted from workflow files and code,
  not from executed ARM/MSVC binaries — the validation gap in §7 is itself
  a finding, not a formality.
