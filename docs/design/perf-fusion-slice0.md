# Node fusion, slice 0: the hand-flattened upper bound (#1298)

Part of [performance findings](performance-findings.md). Slice 0 of
[#1298](https://github.com/thnak/Tessera/issues/1298) asks how much a perfect fusion of the three known
patterns (BoxText, synthetic Text of a View, transparent wrapper) could ever save, before any engine
change. This note holds the **first, pre-#1285 baseline**. The go/no-go decision uses the post-#1285
numbers, so this is not the decision run.

## 1. What was built

`samples/guibench` gets a build-time variant, `-DGUIBENCH_VARIANT=nested|flat` (default `nested`, the app
as authored). `flat` swaps `OrderLine` and `MessageCard` for hand-flattened versions
(`ui/variants/flat/`): the box styles of each removed wrapper moved onto the surviving node. The variant
is staged into `ui/variant/` (gitignored) at configure time, so one source tree holds one variant.

| Row | nested nodes | flat nodes | what went |
|---|---:|---:|---|
| `OrderLine` | 15 | 10 | `c-order>num`, `avatar>avatar-text`, `pill>pill-text`, `c-amount>amount` become one Text each; `c-progress` is folded into `track` as a margin |
| `MessageCard` | 8 | 7 | `msg-avatar>msg-initials` becomes one Text |

`c-status` stays: it fixes the 160 px cell and the pill's width depends on its text, so no static
style can replace it. An implicit fuser would not remove it either.

**Pixel identity.** `samples/guibench/flat-compare.sh` captures the Overview and Messages pages of both
builds headless (lavapipe) at 30 and 300 rows, at 800 and 2400 px height (the tall window paints rows a
content-visibility park would otherwise skip), and compares the PNGs byte for byte: 8 of 8 identical.
Hover and animation states are not compared.

## 2. Setup

- Linux box thnak-server, GCC (gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0), Release, lavapipe, weston headless, `ccache`, -j6.
- Both binaries built from the same tree at `1ba4317ea` plus the variant change.
- `taskset -c 2 guibench --rows N --bench 15`, rounds interleaved (nested then flat, rows 30, 300, 3000),
  5 rounds. The table is the median over rounds of each run's `main_cpu_median_ms` (UI-thread CPU time
  until the first presented frame); the ranges are min-max over the 5 rounds. See
  [`bench-isolated.sh`](../../samples/guibench/bench-isolated.sh) for why the CPU column is the one to read.
- **The box was shared**: other sessions ran builds and benches during the runs (load average 2-6), so the
  ranges are wide (20-60% on the cheap probes). Treat differences inside the ranges as noise.

## 3. Physical node count and memory

| rows | nested nodes | flat nodes | change | nested resident MiB | flat resident MiB |
|---:|---:|---:|---:|---:|---:|
| 30 | 871 | 721 | 17% | 149 | 149 |
| 300 | 5191 | 3691 | 29% | 159 | 154 |
| 3000 | 48391 | 33391 | 31% | 259 | 228 |

## 4. Per-probe UI-thread CPU (main_cpu_median_ms)

### 3000 rows

| probe | nested ms | flat ms | change | nested range | flat range |
|---|---:|---:|---:|---|---|
| idle | 0.82 | 0.90 | -10% | 0.78-1.30 | 0.79-1.30 |
| menu | 2.16 | 2.01 | 7% | 1.82-3.32 | 1.91-3.29 |
| compare | 3.45 | 3.44 | 0% | 3.12-4.75 | 3.06-4.80 |
| filter | 78.65 | 62.60 | 20% | 71.33-97.62 | 62.39-81.77 |
| sort | 52.48 | 49.05 | 7% | 48.84-64.94 | 44.49-59.74 |
| search | 125.64 | 95.15 | 24% | 116.13-158.86 | 93.40-134.24 |
| segment | 3.51 | 3.78 | -8% | 3.18-5.11 | 3.14-5.09 |
| page-messages | 43.92 | 43.37 | 1% | 43.16-51.02 | 41.66-51.18 |
| live-tick | 1.99 | 1.61 | 19% | 1.50-2.43 | 1.51-2.44 |
| hover | 1.77 | 1.56 | 12% | 1.46-2.26 | 1.46-2.26 |
| scroll | 19.97 | 17.19 | 14% | 18.76-23.44 | 16.47-20.24 |
| struct3 | 9.46 | 6.82 | 28% | 7.88-10.86 | 6.47-9.33 |

### 300 rows

| probe | nested ms | flat ms | change | nested range | flat range |
|---|---:|---:|---:|---|---|
| idle | 0.78 | 0.79 | -1% | 0.73-1.21 | 0.72-1.19 |
| menu | 1.43 | 1.37 | 4% | 0.95-1.64 | 0.94-1.63 |
| compare | 2.31 | 2.10 | 9% | 2.06-3.04 | 2.06-3.02 |
| filter | 9.38 | 8.33 | 11% | 8.16-10.95 | 7.23-9.70 |
| sort | 9.22 | 7.85 | 15% | 7.10-9.82 | 6.30-8.59 |
| search | 14.29 | 12.16 | 15% | 13.92-17.61 | 11.90-15.56 |
| segment | 2.63 | 2.80 | -7% | 2.03-3.08 | 2.10-3.09 |
| page-messages | 11.40 | 9.18 | 19% | 9.23-11.93 | 8.75-11.28 |
| live-tick | 1.10 | 1.17 | -7% | 0.89-1.49 | 0.86-1.48 |
| hover | 1.08 | 1.02 | 5% | 0.83-1.47 | 0.83-1.39 |
| scroll | 7.01 | 5.72 | 18% | 5.17-7.19 | 4.41-5.98 |
| struct3 | 1.94 | 2.04 | -5% | 1.56-2.73 | 1.46-2.54 |

### 30 rows

| probe | nested ms | flat ms | change | nested range | flat range |
|---|---:|---:|---:|---|---|
| idle | 0.95 | 0.79 | 18% | 0.70-1.11 | 0.71-1.11 |
| menu | 1.16 | 0.92 | 21% | 0.89-1.41 | 0.89-1.39 |
| compare | 2.01 | 2.01 | -0% | 1.94-2.75 | 1.95-2.74 |
| filter | 3.73 | 3.23 | 13% | 3.59-4.78 | 3.07-4.24 |
| sort | 3.80 | 2.98 | 22% | 3.39-4.70 | 2.84-3.98 |
| search | 4.40 | 3.35 | 24% | 4.04-5.51 | 3.22-4.59 |
| segment | 2.25 | 2.37 | -5% | 1.99-2.83 | 1.94-2.80 |
| page-messages | 6.47 | 6.06 | 6% | 6.36-7.90 | 5.66-7.25 |
| live-tick | 0.88 | 0.82 | 7% | 0.84-1.35 | 0.80-1.35 |
| hover | 0.84 | 0.85 | -2% | 0.76-1.25 | 0.75-1.25 |
| scroll | 2.44 | 2.26 | 7% | 2.05-2.74 | 1.63-2.45 |
| struct3 | 1.17 | 1.29 | -10% | 1.13-1.88 | 1.11-1.80 |

## 5. Reading

- The node count falls 31% at 3000 rows (48,391 to 33,391), the expected 5 per order row.
- The probes that walk every node (`filter`, `search`, `struct3`) are 20-28% cheaper at 3000 rows, and the
  flat range sits below the nested one at the median but the ranges overlap. `sort` (7%) and
  `page-messages` (1%) gain little: their cost is not the per-node constant.
- The cheap probes (`idle`, `menu`, `compare`, `segment`, `hover`, `live-tick`) move by -10% to +19%, inside
  the noise of the shared box. **The "no probe slower" bar cannot be judged from this run.**
- Against the bar (at least 25% on the summed per-node phases, no probe slower): the heavy probes are at or
  just under it and the baseline is pre-#1285, where whole-tree walks dominate and hide the per-node
  constant. The decision run is still to come.

## 6. Not done yet (slice 0 is not complete)

1. **Phase split** (layout input, layout engine, scene style sync, paint) for a cold first frame and a steady
   text-change frame. `guibench` only reports totals; this needs per-phase counters or a `perf` profile of
   one probe on each variant.
2. **Allocations per frame** (`frame_alloc_probe`) for both variants.
3. **Fusible share**: the compiler analysis that counts, per scene, the nodes matching each pattern and the
   ones that pass the closed-world proof. Expected gain is roughly this upper bound times that share.
4. **Rerun after #1285**, on a quiet box, and decide.

## 7. Reproducing

```bash
# in two extracted copies of the same tree (the variant is staged per source tree)
cd samples/guibench
cmake --preset release -DTESSERA_SOURCE_DIR=<tree> -DGUIBENCH_VARIANT=flat    # or nested
cmake --build --preset release --target guibench -j6
samples/guibench/flat-compare.sh <nested-root> <flat-root>
taskset -c 2 ./build/release/guibench --rows 3000 --bench 15
```
