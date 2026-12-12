# Animation scaling: pinned probe and verdicts (Phase 1, P3)

Campaign Phase 1 evidence gate (backlog P3). The Phase 0 audit's animation claims were asserted
from code reading; this note pins them with a measurement. The probe is
`tests/benchmarks/cpu/animation_scale_probe.cpp` (CTest `animation_scale`, label
`uninstrumented_baseline`, Release-only: a Debug build exits 77, the same skip as `cpu_benchmark`).
It drives `AnimationRuntime` directly — the unit every claim is about — with a `ManualClock`
supplying fixed dt steps, and counts allocations with a replaced global `operator new` copied from
`tests/benchmarks/memory/alloc_per_frame_tests.cpp`. Allocation counts are exact for a given
binary and the probe fails if a measured tick's count drifts between ticks; µs medians are printed
trend-only and nothing asserts on them. The fix targets in the last section are Phase 3 work; this
slice changes no runtime code.

## Workloads

| Row | Shape | Question |
| --- | --- | --- |
| `active_scaling` | N infinite `transform` animations (1 s, linear), N ∈ {1, 10, 100, 1000} | What does one more running animation cost per tick? |
| `held_scaling` | N settled `fill:forwards` opacity entries + 1 active mover (the transform above) | Does an unchanged fill cost anything per tick? |
| `paused_scaling` | N paused opacity entries + 1 active mover | Same question for paused entries |
| `control_ops` | `pause_target` / `stop_target` / `restart(id)` on the last-started target among E ∈ {100, 1000} entries (10 rounds, median) | How do control ops scale with E? |
| `sample_window` | One 2 s opacity animation ticked 1 s total in 1 / 60 / 3600 steps | Does dt accumulation drift? |

Measured ticks: 4 warm-up (vectors reach steady capacity, first held fill reported), then 12
counted ticks at dt = 1/60. Settled entries are pinned with one uncounted `tick(0.05)` past their
0.01 s duration. Control victims sit last in the entry list, so a linear scan to reach them is at
its longest. `sample_window` ends mid-iteration (progress 0.5): at t = duration an infinite
animation wraps to its start value and every step count would agree trivially.

## Machine and build

Recorded 2026-12-12 on the Linux x64 perf lane: Intel Xeon E5-2680 v4 @ 2.40 GHz (28 logical
cores, shared — µs medians moved up to ~1.7× between two runs while allocation counts were
bit-identical, which is why only allocations are pinned), GCC 15.2.0, CMake 4.2.3, Ninja, Release
(`-O3`, mold linker), worktree branch `perf/phase1-baseline`.

## Results (pinned run)

Allocation counts below are exact and reproducible (re-ran identically off-grid at N = 42 / 250:
active 85 / 501, held 45 / 253 — the formulas, not just the grid points). µs are this run on a
shared box; treat as trend.

| Row | N/E | allocs/tick (or /op) | samples/tick | µs median |
| --- | --- | ---: | ---: | ---: |
| active_scaling | 1 | 3 | 1 | 1.6 |
| active_scaling | 10 | 21 | 10 | 14.6 |
| active_scaling | 100 | 201 | 100 | 152.7 |
| active_scaling | 1000 | 2001 | 1000 | 1637.1 |
| held_scaling | 1 | 4 | 2 | 3.0 |
| held_scaling | 10 | 13 | 11 | 13.6 |
| held_scaling | 100 | 103 | 101 | 119.1 |
| held_scaling | 1000 | 1003 | 1001 | 1199.2 |
| paused_scaling | 1 | 4 | 2 | 1.9 |
| paused_scaling | 10 | 13 | 11 | 3.8 |
| paused_scaling | 100 | 103 | 101 | 29.2 |
| paused_scaling | 1000 | 1003 | 1001 | 150.5 |
| control_ops (100) | — | 0 / 0 / 0 | — | 0.27 / 0.93 / 0.57 |
| control_ops (1000) | — | 0 / 0 / 0 | — | 3.6 / 5.8 / 4.0 |
| sample_window | 1 / 60 / 3600 steps | — | 1 | final value 0.500000000 in all three |

## Verdicts

**Active cost is exactly linear, 2 allocs + O(sample work) per animation per tick.**
`active_scaling` fits `2N + 1` at every grid point, and N = 1 reproduces the committed
`animated/idle = 3` budget row (`tests/golden/perf/alloc_budget.json`). The per-animation two are
the sampled declaration vector (`src/ui/animation/keyframes.cpp:237`, copied per entry per tick in
`sample_keyframes`) and the interpolated value string for transform (`keyframes.cpp:245`, moved
into the declaration; its length exceeds the small-string buffer). The `+1` is
`std::vector<AnimationEntry> finished` (`src/ui/animation/runtime.cpp:120`), allocated every tick
even when nothing finishes. The samples vector itself is reserved once per tick
(`runtime.cpp:178`) — one block total, not per entry. At N = 1000 the µs column is ~0.95–1.6 ms
depending on box load, i.e. 1000 running animations already eat most of a 60 Hz frame inside
`tick` before style, layout or paint run.

**Settled fills are re-sampled every tick — confirmed, and it is the audit's worst row.**
`held_scaling` fits `N + 3`: the mover's 3 plus exactly 1 allocation per held fill per tick (its
declaration vector; an opacity value short enough to stay in the small-string buffer adds none).
The cause is the fills loop in `tick` (`runtime.cpp:185-194`): every settled entry is re-sampled
via `sample_entry` on every tick, `fill_reported` only suppresses the dirty flag, not the work.
1000 held fills behind one mover cost 1003 allocs/tick and ~0.7–1.2 ms/tick of pure re-sampling of
values that cannot change (their `elapsed` is pinned at settle, `runtime.cpp:134`). This is the
same settled-resample cost the audit flagged; issue #200 removed the repaint it caused, not the
sampling behind it. Note the samples are still delivered every tick because style overlays are
rebuilt from them each sync (`runtime.hpp:111-114`) — skipping the re-sample needs the overlay
side to treat held samples as already-applied, see Phase 3 below.

**Paused entries cost the same allocations as held ones.** `paused_scaling` is also `N + 3`. Paused
entries skip the advance loop (`frozen()`continue, `runtime.cpp:122-124`) but are still sampled in
the entries loop (`runtime.cpp:179-184`), so a paused animation next to a mover costs its
declaration vector every tick. (µs grow more slowly than held — the settled fill's pinned end value still interpolates to the
same string each tick, a paused entry's frozen mid-value is cheaper to format — but the allocation
count, the pinned quantity, is identical.)

**Control ops are allocation-free and linear in E.** All three ops allocate 0 at E = 100 and
E = 1000; the cost is pure scanning. µs grow ~10× for 10× entries with the victim last: every op
is a linear scan over `entries_` (and `fills_` where applicable) — `pause`/`restart`/`stop` by id
(`runtime.cpp:218-236`, `:366-408`), the target and target+name forms (`:238-364`), plus a second
pass in the stop forms. Nothing here is hot today (≤ ~6 µs at E = 1000), but there is no index and
no cap: control cost and tick cost both grow without bound in the number of live animations, which
is the audit's "no cap on simultaneous animations" point made numeric.

**dt accumulation does not drift.** `sample_window` lands on 0.500000000 for 1, 60 and 3600 steps
(the probe asserts |value − single-tick| ≤ 1e-6 and exits nonzero otherwise). `now_`/elapsed
accumulation in `tick` (`runtime.cpp:118`, `:126`) is clean at frame-scale step counts.

## After: Phase 2 P3 (retained tick scratch)

Landed in Campaign Phase 2 (backlog P3). `AnimationRuntime::tick_into` writes into a caller-owned
`AnimationTickResult` whose sample slots (and every declaration string inside them) are overwritten
in place; the finished-entry and callback lists are runtime scratch. Settled fills and frozen
(paused/suspended) entries re-emit their stored declarations — a fill that finished this tick
always samples fresh (its elapsed was just clamped), a restart clears the cache, and an
`Add`/`Accumulate` entry re-samples unless its earlier-same-target count still matches the stored
one. The frame pipeline retains the buffer across frames and `FrameTick::animation` borrows it
(a by-value member would force the samples out of the pipeline every frame, defeating retention).
The probe drives the retained form, as the pipeline does.

Before (pinned above) -> after, same probe, same machine class (allocations exact; µs trend-only):

| Row | N/E | allocs/tick before | allocs/tick after | µs before | µs after |
| --- | --- | ---: | ---: | ---: | ---: |
| active_scaling | 1 | 3 | 0 | 1.6 | 1.2 |
| active_scaling | 10 | 21 | 0 | 14.6 | 10.1 |
| active_scaling | 100 | 201 | 0 | 152.7 | 99.5 |
| active_scaling | 1000 | 2001 | 0 | 1637.1 | 916.1 |
| held_scaling | 1 | 4 | 0 | 3.0 | 1.1 |
| held_scaling | 10 | 13 | 0 | 13.6 | 1.3 |
| held_scaling | 100 | 103 | 0 | 119.1 | 3.2 |
| held_scaling | 1000 | 1003 | 0 | 1199.2 | 32.2 |
| paused_scaling | 1 | 4 | 0 | 1.9 | 1.1 |
| paused_scaling | 10 | 13 | 0 | 3.8 | 1.9 |
| paused_scaling | 100 | 103 | 0 | 29.2 | 10.2 |
| paused_scaling | 1000 | 1003 | 0 | 150.5 | 98.7 |

`control_ops` and `sample_window` unchanged (0 allocs/op; 0.500000000 at 1/60/3600 steps).
Sample counts per tick are unchanged in every row (the held/paused samples are still delivered —
overlays rebuild from them — but their strings are no longer rebuilt). `alloc_per_frame_tests`
`animated/idle` and `animated/paint-dirty` measured 3 -> 0 on the GCC lane
(`tests/golden/perf/alloc_budget.json` ratcheted down; the MSVC rows keep their last measured
budget until that lane re-measures).

## Phase 3 fix targets

Items 1 and 2 below are DONE (Phase 2 P3, above). Item 3 remains open.

1. **Scratch reuse in `tick`** — DONE (Phase 2 P3). — hoist the `finished` vector (`runtime.cpp:120`) and move
   `AnimationTickResult` sampling to a `tick_into`-style scratch/caller-owned buffer, mirroring
   `SpringRuntime::targets_into` (`src/ui/animation/spring_runtime.cpp:123`). Target: the `+1`
   constant and, with declaration buffers reused, the per-entry `2N`. Deliverable check:
   `animated/idle` drops below 3 in `alloc_budget.json` and `active_scaling` flattens here.
2. **Skip settled (and paused-frozen) re-sampling** — DONE (Phase 2 P3). — in the fills loop (`runtime.cpp:185-194`)
   and the entries loop for frozen entries (`:179-184`), reuse the last sampled declarations
   instead of calling `sample_entry` again; keep delivering the sample (overlays rebuild from it)
   but stop rebuilding its strings. Target: `held_scaling` and `paused_scaling` allocs/tick go
   flat in N. Held entries' values are immutable while settled, and a paused entry's sample is
   immutable while paused, so caching at settle/pause time is semantics-preserving.
3. **Id/target index** — replace the linear scans in the control ops (`runtime.cpp:218-433`) with
   an id → position map (entries are removed by compaction, so positions need care) or a stable
   slot table; target: `control_ops` µs flat in E. A cap on simultaneous animations, if adopted,
   belongs with this index (the probe's rows are the before-numbers either way).

## Reproduce

```sh
cmake --preset release
cmake --build build/release -j 28 --target animation_scale_probe
./build/release/tests/benchmarks/cpu/animation_scale_probe        # full grid
./build/release/tests/benchmarks/cpu/animation_scale_probe 42 250 # off-grid counts
ctest --test-dir build/release -R animation_scale --output-on-failure
```

No-regression companions: `held_animation` and `alloc_per_frame` (both pass; this slice touches no
runtime code).
