# Node fusion, slice 0: the hand-flattened upper bound (#1298)

Part of [performance findings](performance-findings.md). Slice 0 of
[#1298](https://github.com/thnak/Tessera/issues/1298) asks how much a perfect fusion of the three known
patterns (BoxText, synthetic Text of a View, transparent wrapper) could ever save, before any engine
change. This note holds two runs: a first baseline taken before the structure journal work (section 8, kept for
reference) and the decision run on `main` at `ced3b651c` (sections 2 to 7). GitHub still listed #1285 as open
when the decision run was taken; the run measures whatever `main` had.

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

## 2. Setup (decision run)

- Linux box thnak-server, GCC (gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0), Release, lavapipe, weston headless, `ccache`, -j6.
- Both binaries built from `main` at `ced3b651c` plus the variant change.
- `taskset -c 2 guibench --rows N --bench 15`, rounds interleaved (nested then flat, rows 30, 300, 3000), 5
  rounds. Each cell is the median over rounds of the run's `main_cpu_median_ms` (UI-thread CPU time until
  the first presented frame); ranges are min-max over the 5 rounds. See
  [`bench-isolated.sh`](../../samples/guibench/bench-isolated.sh) for why the CPU column is the one to read.
- The box was shared (other sessions built and benched during the run), but the ranges are tight (a few
  percent on the cheap probes), so the differences below are real at the 5% level.

## 3. Physical node count and memory

| rows | nested nodes | flat nodes | change | nested resident MiB | flat resident MiB |
|---:|---:|---:|---:|---:|---:|
| 30 | 871 | 721 | 17% | 149 | 149 |
| 300 | 5191 | 3691 | 29% | 159 | 154 |
| 3000 | 48391 | 33391 | 31% | 259 | 229 |

## 4. Per-probe UI-thread CPU (main_cpu_median_ms)

### 3000 rows

| probe | nested ms | flat ms | change | nested range | flat range |
|---|---:|---:|---:|---|---|
| idle | 1.30 | 1.32 | -1% | 1.29-1.33 | 1.30-1.33 |
| menu | 3.36 | 3.31 | 2% | 3.33-3.42 | 3.30-3.36 |
| compare | 4.81 | 4.80 | 0% | 4.75-4.93 | 4.78-4.95 |
| filter | 105.93 | 87.16 | 18% | 87.95-108.96 | 81.26-92.12 |
| sort | 67.80 | 63.22 | 7% | 65.48-70.88 | 60.79-65.55 |
| search | 168.15 | 139.62 | 17% | 157.10-176.29 | 134.77-142.62 |
| segment | 5.18 | 5.15 | 1% | 5.10-5.24 | 5.12-5.16 |
| page-messages | 55.86 | 53.95 | 3% | 54.24-56.01 | 49.74-54.75 |
| live-tick | 2.45 | 2.46 | -1% | 2.43-2.52 | 2.44-2.55 |
| hover | 2.42 | 2.30 | 5% | 2.37-2.45 | 2.27-2.39 |
| scroll | 25.49 | 21.61 | 15% | 24.32-26.64 | 20.23-23.33 |
| struct3 | 11.70 | 9.61 | 18% | 11.18-12.50 | 9.44-10.32 |

### 300 rows

| probe | nested ms | flat ms | change | nested range | flat range |
|---|---:|---:|---:|---|---|
| idle | 1.21 | 1.20 | 1% | 1.20-1.25 | 1.16-1.21 |
| menu | 1.63 | 1.63 | 0% | 1.56-1.66 | 1.47-1.64 |
| compare | 3.08 | 3.03 | 2% | 3.00-3.18 | 2.83-3.60 |
| filter | 11.54 | 9.92 | 14% | 10.31-12.13 | 9.72-10.42 |
| sort | 10.07 | 8.64 | 14% | 9.34-10.34 | 8.42-8.90 |
| search | 18.00 | 15.50 | 14% | 16.66-19.12 | 15.09-16.24 |
| segment | 3.09 | 3.11 | -1% | 2.89-3.12 | 3.08-3.20 |
| page-messages | 12.09 | 11.14 | 8% | 11.77-12.29 | 10.58-12.17 |
| live-tick | 1.50 | 1.50 | -0% | 1.50-1.51 | 1.39-1.55 |
| hover | 1.42 | 1.42 | -0% | 1.39-1.44 | 1.37-1.47 |
| scroll | 9.10 | 6.79 | 25% | 7.23-9.16 | 5.83-10.60 |
| struct3 | 2.76 | 2.58 | 7% | 2.58-2.83 | 2.54-4.15 |

The `first_ms` of the `idle` probe (wall ms: 30: nested 76.7 flat 76.5; 300: nested 73.2 flat 76.5; 3000: nested 73.1 flat 78.3) is paced to the frame deadline, so it says nothing about the cold frame; see section 7.

## 5. Fusible share (what the three patterns would really remove)

`tools/bench/fusion_share.py` reads the IR JSON of `tessera_codegen --emit-ir` and the app's stylesheets and
counts, per component, the nodes matching each pattern and the ones that pass a conservative closed-world
proof (a rule whose rightmost compound can match the inner element and sets a blocked property fails it;
ancestors and pseudo-classes are ignored, so it over-blocks). Run on guibench (Overview, 3000 orders):

| component | instances | nodes | BoxText matches | pass lenient | pass strict | transparent wrappers |
|---|---:|---:|---:|---:|---:|---:|
| `OrderLine` | 3000 | 15 | 4 | 4 | 4 | 0 |
| `KpiCard`, `SegmentButton`, `App`, `OverviewPage` | 4, 1, 1, 1 | | 1, 1, 5, 1 | all | all | 0 |
| total (weighted) | | 45,130 | 12,011 | 12,011 | 12,011 | 0 |

- **The implicit patterns reach 4 of the 5 nodes per order row that the hand-flat variant removes.** The
  fifth is `c-progress>track`, a single-child wrapper that *has* a class and a width, so it is not a
  transparent wrapper under #1298's definition (no class, style or handler). guibench has no transparent
  wrapper and no synthetic Text (`<View>text</View>`) at all, so those two patterns gain nothing here.
- Fusible: 12,011 of 48,391 measured nodes (24.8%) against 15,000 (31.0%) for the hand-flat variant, so the
  expected real gain is roughly 0.8 times the upper bound of section 4.
- Every BoxText inner Text passes both policies: the stylesheet gives these Texts font and color only.

## 6. Reading against the go/no-go bar

The bar of #1298: at least 25% faster on the per-node phases, for both the cold frame and the steady
text-change frame, and no probe slower.

- **Steady text-change frame** (`live-tick`, `hover`): -1% and 5%. A scoped frame never walks the 15,000
  removed nodes, so there is nothing to save.
- **Cold frame**: not measured (section 7). `filter`, `search` and `page-messages` are the nearest proxies, since they rebuild or re-sync most of the tree: 18%, 17% and 3%.
- **Heavy probes** (`filter`, `search`, `struct3`, `scroll`, `sort`): 18%, 17%, 18%, 15% and 7% at 3000 rows
  with the upper bound (in the order filter, search, struct3, scroll, sort); about 0.8 times that for the implicit patterns. These are the frames that
  still walk every node.
- **No probe is slower** (cheap probes within +-2%).

The bar (25%) is **not met**, even by the hand-flat upper bound. By the owner's rule the result is
"measured, not worth it" for slices 1-4 of #1298. That decision belongs to the owner; the numbers are here.
Two caveats: the heavy probes are the ones a structure-journal follow-up (scoped walks) may shrink further,
which would shrink the per-node share too; and the gain on memory (-12% resident, -31% nodes) is real
and independent of the CPU bar.

## 7. Not done

1. **Phase split by phase timer.** `guibench` reports only the total UI-thread CPU. A `perf record` of the
   whole process attributes about a third of the samples to unresolved lavapipe JIT frames (the rasterizer
   shares the process), and the rest is a flat profile of style, sync and allocator symbols with no single
   phase above 11%, so it does not give a clean phase split.
2. **Allocations per frame.** `frame_alloc_probe` runs a synthetic scene, not guibench.
3. **Hover and animation pixel identity** of the two variants.
4. **A true cold-frame measurement** (first frame after start, per phase).

## 8. First baseline (before the structure journal work, kept for reference)

Same setup on `1ba4317ea`, shared box with load 2-6 and wide ranges. Node counts and the pixel check were
the same. At 3000 rows: `struct3` 28%, `search` 24%, `filter` 20%, `live-tick` 19%, `scroll` 14%, `sort` 7%,
`page-messages` 1%; the cheap probes moved by -10% to +12% inside the noise. The decision run above
supersedes it.

## 9. Reproducing

```bash
# in two extracted copies of the same tree (the variant is staged per source tree)
cd samples/guibench
cmake --preset release -DTESSERA_SOURCE_DIR=<tree> -DGUIBENCH_VARIANT=flat    # or nested
cmake --build --preset release --target guibench -j6
samples/guibench/flat-compare.sh <nested-root> <flat-root>
taskset -c 2 ./build/release/guibench --rows 3000 --bench 15
# the fusible share
build/release/tessera/src/compiler/codegen/tessera_codegen --check --out /tmp/x --emit-ir app.ir.json \
  --namespace guibench --root . --dev-dir src ui/App.tsx
python3 tools/bench/fusion_share.py --ir app.ir.json --css ui/app.css ui/cards.css ui/table.css \
  --only-prefix ui/ --weight OrderLine=3000 --weight MessageCard=0 --weight MessagesPage=0
```
