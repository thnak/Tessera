# Chart scaling — pinned measurement (Phase 1, P5 evidence gate)

The Phase 0 audit ([performance-audit-2026-12.md](performance-audit-2026-12.md) §3) found two
chart ingestion engines with opposite scaling and left the numbers to Phase 1: this probe pins
them. The executable is `chart_scale_probe` (`tests/benchmarks/cpu/`); the ctest lane
`chart_scale` runs it against `tests/golden/perf/chart_scale_budget.json`
(`LABELS uninstrumented_baseline`, `SKIP_RETURN_CODE 77` off NDEBUG).

## Workloads

Deterministic data (fixed-seed LCG values in [0,100); timestamps 0.1 s apart). Allocation
counts and bytes are exact (a replaced global `operator new`, the
`alloc_per_frame_tests` technique); times are medians over the stated reps and trend-only.
Every options row uses the public API on an 800×300 bar chart, animations off, snap mode, no
text backend; each rep settles a fresh raster outside the counted region.

| Row | What it times and counts |
|-----|--------------------------|
| `ring_append_N` | N × `ChartSeriesRing::append` into a pre-sized ring (N = 1k/10k/100k) |
| `ring_decimate_C` | `decimate_min_max` over a 100k ring at C = 128/512/2048 columns |
| `options_validate_N` | `validate_chart_options` on an N-point spec |
| `options_append_pure_N` | `chart_with_appended` one point (the pure record function) |
| `options_append_data_N` | `OptionsChartRaster::append_data` one point, phase 1 only |
| `options_append_1_N` | phase 1 + `update()` (scene rebuild + rasterize) |
| `options_set_spec_N` | `OptionsChartRaster::set_spec` (same-size data), phase 1 only |
| `options_update_full_N` | `set_spec` + `update()` |
| `options_build_scene_N` | `build_options_chart_scene` alone (the scene rebuild inside `update()`) |
| `sparkline_update_N` | `SparklineRaster::update` after one new sample (480×120) |
| `sparkline_nochange_10000` | `update()` with nothing new (the cached fast path) |

**Rasterizer caveat.** The probe uses the *null* path backend. The ThorVG archive defines its
own global `operator new`/`delete` (`tvgInitializer.cpp`), which cannot link with the counting
replacement (the same reason the sanitizer lanes patch it out — see `cmake/ThorVG.cmake`), so
the probe links with `--allow-multiple-definition` and its own counting definitions win. Every
scene build, copy and validation still runs for real; only the ThorVG pixel work is replaced by
shape validation. `update()` times therefore exclude ThorVG rasterization of the
800×300 image; they are a lower bound on the real `update()` cost.

## Machine

Linux x86-64, Intel Xeon E5-2680 v4 (28 logical cores, single thread measured), GCC 15.2.0,
Release (`-O3 -DNDEBUG`, mold, static libstdc++). Two consecutive runs agreed within ~2 % on
every median; counters were identical.

## Numbers

| Workload | N | allocs | bytes | median |
|----------|---|-------:|------:|-------:|
| `ring_append` | 1 000 | 0 | 0 | 27.5 ns/append |
| `ring_append` | 10 000 | 0 | 0 | 24.9 ns/append |
| `ring_append` | 100 000 | 0 | 0 | 24.3 ns/append |
| `ring_decimate` (128 col) | 100 000 | 0 | 0 | 13.6 ns/sample (257 pts) |
| `ring_decimate` (512 col) | 100 000 | 0 | 0 | 11.9 ns/sample (1 025 pts) |
| `ring_decimate` (2048 col) | 100 000 | 0 | 0 | 12.4 ns/sample (4 097 pts) |
| `options_validate` | 1 000 | 9 | 250 | 1.6 µs |
| `options_validate` | 10 000 | 9 | 250 | 11.1 µs |
| `options_append_pure` | 1 000 | 3 | 24 128 | 0.8 µs |
| `options_append_pure` | 10 000 | 3 | 240 128 | 7.8 µs |
| `options_append_data` (phase 1) | 1 000 | 14 | 32 514 | 7.4 µs |
| `options_append_data` (phase 1) | 10 000 | 14 | 320 514 | 29.9 µs |
| `options_build_scene` | 1 000 | 2 056 | 686 478 | 272 µs |
| `options_build_scene` | 10 000 | 20 059 | 5 913 742 | 3 664 µs |
| `options_append_1` (total) | 1 000 | 2 078 | 1 195 544 | 772 µs |
| `options_append_1` (total) | 10 000 | 20 081 | 10 995 936 | 7 251 µs |
| `options_set_spec` (phase 1) | 1 000 | 15 | 24 634 | 6.8 µs |
| `options_update_full` (total) | 1 000 | 2 076 | 1 059 240 | 753 µs |
| `options_update_full` (total) | 10 000 | 20 079 | 9 635 632 | 7 080 µs |
| `sparkline_update` | 1 000 | 0 | 0 | 113 µs (953 pts) |
| `sparkline_update` | 10 000 | 0 | 0 | 216 µs (953 pts) |
| `sparkline_nochange` | 10 000 | 0 | 0 | 0.04 µs |

Total-work cross-check: growing a series from 0 to N one point at a time through the options
path costs Σ O(k) = O(N²/2). At the measured per-append costs (1k ≈ 0.77 ms, 10k ≈ 7.3 ms),
reaching 10 000 points incrementally costs ≈ 36 s and ≈ 5×10⁷ allocations; reaching 1 000 costs
≈ 0.4 s. The same growth through the ring costs 10 000 × ~25 ns ≈ 0.25 ms and zero allocations.

## Complexity verdicts

**Streaming path — as specified, no surprise.** `ring_append` is flat at ~25 ns/append with
**zero allocations at every size** (the construction allocation is outside the counted region):
O(1) per append, confirmed. `ring_decimate` is an O(N) scan at ~12 ns/sample regardless of
column count (output bounded by `2·(columns+2)`, so the per-column term is noise): linear in
ring size, allocation-free, confirmed. `sparkline_update` does the full-ring decimation the
audit flagged (`sparkline.cpp:82-114`): 113 µs at 1k → 216 µs at 10k for the same 953 emitted
points — the fixed ~100 µs is polyline building plus the null validation, and the growth with N
is the O(N) decimation scan on top. It is still 30–60× cheaper than one options append at the
same N, and the unchanged fast path costs 0.04 µs. Verdict: **O(N) scan per change, 0 allocs —
acceptable at sparkline sizes; the banded decimation the ring already supports would make it
O(columns).**

**Options path — the audit's claim is confirmed, and the cost centre is sharper than §3 said.**
A one-point append is O(N) in every component, and `update()` dominates by two orders of
magnitude over everything else:

- The pure record copy (`chart_with_appended`) is O(N) but cheap: 3 allocations, 0.8 µs at 1k,
  7.8 µs at 10k (the by-value spec copy plus the one growing vector).
- `append_data`/`set_spec` (validate + responsive resolve + spec copies) is also O(N) and
  allocation-light by count (14–15) — 7 µs at 1k, 30 µs at 10k — but it copies the whole data
  vector twice (320 KB at 10k), which is the O(N) term that grows bytes, not count.
- `update()` is the wall: its scene rebuild alone (`options_build_scene`) is
  **≈2 allocations per data point** (2 056 at 1k, 20 059 at 10k) and 272 µs → 3 664 µs,
  i.e. O(N) allocations and O(N) time per change, plus the full-image pixel fill and (with a
  real backend) the O(W·H) raster. `options_append_1` and `options_update_full` measure the
  same total (772 vs 753 µs at 1k; 7 251 vs 7 080 µs at 10k): the copy is not the problem —
  replacing the whole series costs exactly what appending one point costs, because both rebuild
  and re-rasterize everything. There is **no caching to be pleasantly surprised by**: at 10k
  points one append allocates 20 081 times and 11 MB.

So the audit's "O(N) copy + validate + scene rebuild + O(W·H) raster per change, O(N²) at
stream rates" holds with numbers; the refinement is that copy+validate are only ~1 % of the
total. The quadratic term is the per-change scene rebuild (allocations ≈ 2N, time ≈ 0.37 µs per
point at 10k) plus the full-image fill/raster.

## What Phase 3 (P5) should target first

1. **Incremental options rebuild** (the big win): an in-place append that reuses the held scene
   and tween records, invalidates only the appended items' range, and re-rasterizes the affected
   band instead of the whole 800×300 image. Target: `options_append_1` allocations from ~2N to
   O(1) and time from O(N + W·H) to O(appended + band). This is the audit's P5 item; the probe's
   `options_append_1_N`/`options_update_full_N` rows are its before/after gate.
2. **Banded sparkline decimation**: reuse `sample_range_for_columns` (already used by the line
   chart's band updates) so a one-sample change costs O(columns), not O(N). Target:
   `sparkline_update_10000` from 216 µs to the 1k row's ~113 µs floor.
3. **Running validation extents** (smaller): `validate_chart_options` rescans all data per change
   (11 µs at 10k, 9 allocs) — worth folding into the incremental append's dirty-range tracking,
   not worth a standalone change.

Explicitly not a problem: the ring, decimation and the `chart_with_appended` copy. Streaming
charts should keep using them; the options path is for records that change wholesale.

## After: incremental append (same machine, same probe)

`OptionsChartRaster::append_data` now appends in place (`chart_append_in_place`, reporting a
`ChartAppendEffect` dirty range) and, when the appended values stay inside the nice domains the
held scene was built with, refills the held scene in place (`options_chart_incremental_*`): bar
rects recomputed at the new band size in their existing buffer, merged shapes rewritten segment
by segment, scatter marks spliced after the series' held range, line points overwritten. The
tween then updates from the refilled records exactly as after a rebuild — same keys, same
geometry, same settle — so animated and static frames are bit-identical either way (the
refill-vs-rebuild fuzz over bar/line/area/scatter/bubble, animated and snap, compares scenes and
pixels exactly). `ChartTween::update` gained the matching settle fast path: an update that can
only settle no longer sorts keys and rebuilds every item to discard them.

| Workload | N | before allocs | after allocs | before median | after median |
|----------|---|--------------:|-------------:|--------------:|-------------:|
| `options_append_1` | 1 000 | 2 078 | **20** | 772 µs | 498 µs |
| `options_append_1` | 10 000 | 20 081 | **20** | 7 251 µs | 2 402 µs |
| `options_append_data` | 10 000 | 14 | 13 | 29.9 µs | 24.2 µs |
| `options_update_full` | 10 000 | 20 079 | 20 076 | 7 080 µs | 5 449 µs |

Bytes on the append row fall from 10 995 936 to 6 160 498 at 10k: the remainder is the grown
data vector's copy-free capacity growth, the one records buffer the tween match needs, and the
retained images. `options_update_full` is unchanged by design — a wholesale replace has no
dirty range to reuse, and its cost is the honest O(N). What still costs O(N) per append, by
design: validation (one O(N) finite scan, 11 µs at 10k), the tween key match over the records
(now O(N) with no sort and no item rebuild on settle), and the full-image pixel fill plus
rasterize in `update()` — the ThorVG premultiply contract assumes a whole-buffer pass, so a
banded raster would need the rasterizer fix first; the probe (null backend) makes that term a
lower bound in any case. Appends that leave the held domains, slide a window, carry
annotations or text, or use a non-plain bar fill fall back to the full rebuild with identical
output.

Sparkline banded decimation was not done: `sparkline_update_10000` still scans the ring
(213 µs, 0 allocs, unchanged). It needs the decimated output held across updates, which is a
sparkline state change rather than a ≤30-line swap.
