# Performance Campaign — Phase 9 Closeout (2026-12-12)

Final reprofiling pass (§13 Phase 9) on the integrated tree (PRs #1699 +
#1700). Machine: Linux, Xeon E5-2680 v4 (28 logical cores, AVX2), GCC 15.2
Release, mold. ARM/macOS excluded from the validation matrix by project
decision (post-V1) — no claim here covers them.

## Headline numbers, Phase 1 baseline → closeout

| Metric | Phase 1 | Closeout | Note |
|---|---|---|---|
| first style+layout (12k nodes) | 62.7 ms | 62.3 ms | unchanged within noise (the Dec fixes already landed pre-campaign) |
| full paint to draw lists | 3.13 ms | 3.02 ms | |
| one-text layout+paint | 0.90 ms | 1.02 ms | noise band on this box |
| idle allocs/frame | 0 | 0 | floor held throughout |
| animated idle allocs/frame | 3 | **0** | P3 `tick_into` retained scratch |
| active anims allocs/tick (N=1000) | 2001 | **0** | `animation_scale_probe` |
| held fills allocs/tick (N=1000) | 1003 | **0** | settled entries re-emit from cache |
| options-chart append-1 allocs (@10k) | 20,081 | **20** | P5 incremental refill |
| row-layout dirty-1-of-2000 visits | 2000 (848 µs) | **1 (19.9 µs)** | P9 the old engine's patch 17 |
| damage dependency visits (nested scene) | 9 | **3** | P4 fused walk |
| spanned-text allocs/repaint | 9 | **4** | P6a keyed cache |
| text-shadow paint (200-node scene) | 0.81 ms | **0.34 ms** | P6b derived cache |
| `PaintDataRareBlock` | 256 B | **144 B** | P8-O1 alignas drop |
| mask-image parse | per node/frame | **once per value** | P8-O2 cache routing |

## PMU (perf stat, taskset 1 core, user events)

Phase 1 was measured under heavy parallel load (load ≈12, agents building);
Phase 9 on a quiet box (load 0.09). The IPC delta is therefore mostly
measurement environment, stated honestly rather than claimed as campaign
gain:

| Counter (per 1000 instructions) | Phase 1 (loaded box) | Phase 9 (quiet box) |
|---|---|---|
| IPC | 1.056 | 2.328 |
| L1d load misses | 7.82 | 5.65 |
| LLC load misses | 0.966 | 0.015 |
| dTLB load misses | 0.130 | 0.106 |
| branch misses | 0.32% of branches | (multiplexed run; not comparable) |

What survives the environment caveat: the workload is memory-latency shaped
(L1/L2 misses dominate; LLC misses near zero on a quiet box), branch
prediction is clean, and no counter regressed between the two passes under
comparable-rate metrics (L1d and dTLB rates both lower). Hot functions at
closeout (cycles sampling): old engine flex layout, `TextMeasureCache::measure`,
`parse_number` in cold style, malloc/free in cold paths — the same profile
shape as Phase 0 §7, consistent with R1/R2 being structural (flex-solve and
cold style) rather than sweep-able.

## Slice ledger

- **P3 (animation scratch)** — done. 2N+1 → 0 allocs/tick at every scale.
- **P4 (damage fusion)** — done. 3 walks → 1; chaining semantics preserved.
- **P5 (options chart incremental)** — done. Append 20,081 → 20 allocs.
- **P6 (text paint completeness)** — done. Cache-complete sites, flat sink
  index shared with measure cache, text-shadow derived cache. Cold-fence
  cost +241 allocs justified and re-pinned.
- **P8-O1/O2 (RareBlock, mask cache)** — done.
- **P9 (the old engine's patch 17, row keep)** — done. 848 µs → 19.9 µs; 60×120 fuzz
  bit-exact. Fuzz also found and fixed a pre-existing baseline staleness bug.
- **P14 (CascadeTable PropertyId keying)** — **closed as a measured no-op**:
  string-key churn is 44 allocs / 6 KB of 168,987 cold allocs (0.03%) and
  ≤1% of theme_switch — `MatchedStyleMemo` folding already absorbs it.
  Reopen criterion recorded in the audit row.
- **P13, P11, P15** — not started; deferred by decision (tail-latency
  defence, CI-only SIMD, compile-time splits). **P16** (calc for layout),
  **P17** (arbitrary-value preprocessing), **P18** (foreign render surface
  for embedded runtimes like Rive, plus scroll-driven animations) are
  feature/interop backlog, not regressions.

## What did not move (stated plainly)

- Cold first frame remains ~63 ms and old engine flex is still ~73% of it; the
  remaining levers (ADR-085 full typed values, PGO) were consciously not taken.
- `cold_first_frame` still costs ~169k allocations — now fenced, not fixed.
  Its split (scene capture 60% of theme_switch, text measure, the old engine) is the
  honest next target if cold startup ever becomes the priority.
- NodeParts slab / 128B fusion: closed by pointer-distance measurement
  (fresh and churned) in `node-footprint.md` item 4.

## Standing guardrails left behind

`cold_path_probe` (Doc: `perf-phase1-baseline.md`) fences cold paths against
silent regression from steady-state work; `chart_scale_probe`,
`animation_scale_probe`, `list_churn_probe`, `service_scale_probe`,
`row_skip_probe`, `text_repaint_alloc_probe` pin the scaling claims made in
this campaign; production stage timers + `dependency_walk_visits` counters
(`perf-diagnostics-wiring.md`) keep the next campaign honest.
