# Performance Campaign Phase 1 — Baseline Report (2026-12-12)

Machine: Linux, Xeon E5-2680 v4 @2.40 GHz (28 logical cores, AVX2, no
AVX-512), GCC 15.2, Release preset, mold linker. Baseline commit
`290880811`; integration + wiring at `perf/phase1-baseline`. All probes ran
sequentially (no parallel measurement). ARM/macOS are post-V1 per project
direction and are **excluded from this campaign's validation matrix by
decision**, not by oversight: see `performance-audit-2026-12.md` §7 for the
recorded gaps (Android arm64 binary executes nowhere in CI; macOS lane is
nightly-only). No ARM or macOS perf claim is made anywhere in this campaign.

## What Phase 1 delivered

1. **Fresh numbers for the pinned harnesses** (same scenes, same budgets):
   first style+layout 62.7 ms (was 222.6 ms in the 2026-11-24 MSVC record —
   different machine/compiler, so the honest comparison is the Dec-2026
   findings sequence, cold ≈76 ms → 62.7 ms); full paint 3.13 ms; one-text
   layout+paint 0.90 ms; damaged frame 0.09 ms painting 6 nodes.
   Allocations/frame unchanged and exact: idle 0/0, paint-dirty 9/5,
   layout-dirty 0, animated idle **3**.
2. **Four new pinned probes** closing the audit's §4 gaps:
   - `chart_scale_probe` → `perf-chart-scale.md`
   - `animation_scale_probe` → `perf-animation-scale.md`
   - `list_churn_probe` + `service_scale_probe` → `perf-list-services-scale.md`
   - stylesheet baseline re-recorded after drift (blob 36,366 B vs old
     35,458 B; load bytes 409,829 vs 558,266; parse prepare bytes
     3,237,983 vs 4,334,179 — all improved; `stylesheet_benchmark.json`
     refreshed with `--update`, structural counters unchanged).
3. **P1 diagnostics wiring** (`perf-diagnostics-wiring.md`): production stage
   durations (`style_ms`/`layout_ms`/`paint_ms`/`frame_ms`), one
   `FrameDiagnosticsSample` recorded per `end_frame` (previously no producer
   existed at all), `FrameBudgetRecorder` in `WindowHost` publishing
   `frame.time_us`/`frame.budget_us`/`frame.budget_overruns`, and promoted
   counters `dependency_walk_visits`, `text_measure_hit/miss/evict`,
   `sink_shape_hit/miss`. Benchmark medians after wiring: 62.31 ms / 3.06 ms
   — within noise of pre-wiring (62.9 / 3.12), no regression.
   Still unwired, documented honestly: `allocation_bytes` (no byte-counting
   seam), `arena_high_water_bytes` (no frame arena exists — ADR-070),
   `glass_ms`/`glass_backdrop_count` (one-line follow-up).
4. **Stale-doc corrections**: `performance.md` §9 and
   `performance-cpu-benchmark.md` now carry the 2026-12-12 re-baseline;
   `performance-findings.md` §2 rows 5/6/8 re-verified (#1261 fixed and
   closed; #1258 mostly harvested; #1259 narrowed).
5. **Collision fix**: benchmark test `chart_scale` renamed to
   `chart_scale_probe` (the unit suite already owns `chart_scale`).

## Verified verdicts (the numbers Phase 2+ will be judged against)

| Claim | Verdict | Evidence |
|---|---|---|
| Options-chart append is O(N) per point → O(N²) growth | **CONFIRMED, sharper centre** | `options_append_1` at 10k: 20,081 allocs, 7.25 ms; scene rebuild ≈2 allocs/point dominates (~99%); copy+validate ≈1%. Append-1 ≈ full-replace (7.25 vs 7.08 ms). Point-by-point to 10k ≈36 s, ~5×10⁷ allocs |
| Streaming ring is O(1)/append | **CONFIRMED** | 0 allocs at 1k/10k/100k; ~25 ns/append; decimation flat ~12 ns/sample |
| Sparkline re-decimates whole ring per change | **CONFIRMED** (0 allocs) | 113 µs @1k → 216 µs @10k for the same 953 plotted points |
| Animation tick allocs = `2N+1`; held/paused re-sampled | **CONFIRMED** | N=1000 active: 2,001/tick; 1000 held + 1 mover: 1,003/tick; control ops 0 allocs, linear time |
| #1450 "~20% alloc structural recreate" | **PARTIAL — figure refuted** | noop sync 0 allocs; park-hit ~25 allocs; fresh keys N rebuilds as expected. Real new cost: park-restore @10k = 87 ms / 2.59 MB moved, dominated by `Node::remove_child` O(siblings) height rescan (detach-all is O(N²) in time) |
| Background services bounded | **CONFIRMED** | CompletionQueue ~1 alloc/task, 13.5–16.5M tasks/s flat to 100k; wake = exact FIFO ticks (burst 10k ≈157 ticks at budget 64/tick — policy, not waste); DataStore fan-out linear+coalesced (2N) |
| Idle frame allocates 0 | **CONFIRMED** (already gated) | alloc_budget idle rows 0/0 both scenes |

## Guardrails for the optimization loop (Phase 2 onward)

- Every change must re-run the probe that pinned its claim, on this machine
  class, sequentially, and report before/after in the same commit message or
  PR body. Deterministic rows (alloc counts, counters, ticks) must match
  exactly; wall times are trend-only (observed run-to-run swing up to ~1.7×
  under parallel load — the probe docs state this).
- No change lands on a wall-time claim alone when a deterministic counter
  exists for the same quantity.
- Golden bit-exactness (lavapipe/CPU) is unchanged by this campaign; probes
  that rasterize through the null backend (chart) state so explicitly.
- Priority order from here is the audit backlog P3 (animation scratch),
  P4 (damage-walk fusion), P5 (incremental options-chart), P6 (text-paint
  cache completeness), P8 quick wins (RareBlock alignas, mask-parse cache),
  P9 (the old engine row-direction skip), with the `remove_child` height-refresh O(1)
  fix (new, from list-churn evidence) slotted into P8.
- **Cold-path fences (Phase 2):** `tests/benchmarks/memory/cold_path_probe.cpp`
  pins the four paths steady-state probes cannot see, on the 12 001-node
  frame_alloc scene — `cold_first_frame` (the first presented frame: 168 994
  allocs / 28.00 MB, ~14 allocs/node — the headline cold finding: wall time
  tracks the cpu_benchmark first-frame class, allocations do not),
  `structural_churn_insert`/`_remove` (9-node shape change at 3× the
  structural-toggle row: 400 allocs but 4.22 MB — few, large blocks),
  `theme_switch` (41 265 allocs / 8.48 MB for one generation bump) and
  `cache_cold_paint` (the paint window of that frame: 2 388 allocs / 180
  cache misses). Budgets live in `tests/golden/perf/cold_path_budget.json`
  (the probe reads them; `_msvc_*` keys are a provisional 1.25× allowance
  until the first MSVC run re-pins them). Rule: a Phase 2+ slice that moves
  a cold row by more than the JSON tolerance (any increase — deterministic
  rows are exact, wall keys carry ≥10× headroom) must re-measure and
  justify the move in its commit/PR body; a decrease re-pins the JSON down
  in the same commit. First exercise of the rule (P6 text-cache batch): the
  newly keyed paint sites pay first-entry creation on the cold paint
  (+241 allocs cold_first_frame, +238 cache_cold_paint) in exchange for
  permanently fewer repaint allocations (`text_repaint_alloc_probe`: spanned
  9→4 allocs/repaint, cache hits 219→329 in the measured window) — a
  one-time cold cost for a recurring steady win; JSON re-pinned with this
  justification.
  Second exercise (ADR-085 typed style values, slice 3): prepared scalar typed
  entries now populate the per-style typed delta, adding one `std::vector`
  growth per styled node (+116 allocs on `theme_switch`; bytes fall slightly)
  and re-pinning the merged-main decreases in the same JSON.
  Third exercise (slice 5, typed aggregates): prepared aggregate `Ref` entries add
  ten small allocations (8.48 MB -> 8.48 MB, +4 KB) on `theme_switch`; the typed
  values remove the consumer-side aggregate parses and caches on the steady path.

## Remaining Phase 1 gaps (explicit, not silent)

- GPU frame-time budget in CI (gated bench is null-RHI CPU only).
- Busy-scene UI-responsiveness-under-load row (service probe's row is
  idle-scene, trend-only).
- Trend storage for wall times (budgets remain loose pass/fail; porting
  regressions rely on CTest logs).
- #1142 pacer half still lacks a post-fix measurement (windowed, vsync-paced
  harness; scheduled with the Phase 2 profiling pass).
- `performance.md` §9 budgets (4500/1800 ms) remain loose historical rows;
  tightening them is a separate, deliberate ratchet decision.
