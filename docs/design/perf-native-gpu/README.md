# Native GPU comparison: Tessera, egui and gpui-kit on Windows

Part of [performance findings](../performance-findings.md). A repeatable, in-OS comparison of the `app` scenario of
[gui-bench](https://github.com/zortax/gui-bench) (the dashboard of [`samples/guibench`](../../../samples/guibench/README.md))
on a real GPU, so each optimization round can be measured against the same numbers. It complements the Linux
runner in [`samples/guibench/gui-bench/README.md`](../../../samples/guibench/gui-bench/README.md), which runs on
Mesa lavapipe (a software Vulkan driver) behind fakeland (a Wayland compositor), not on a GPU.

**Keep every round.** Each run goes into `results/<date>-<tessera commit>/` and gets one row in section 6, so a later
optimization round compares against the rounds before it. Never overwrite a results directory.

## 1. Method

A Python driver ([`gbdrive.py`](gbdrive.py), standard library and `ctypes` only) starts an app with `--rows N`, sizes its
window to a 1280x800 client area, checks the nine layout points of the suite, then sends **real** mouse and keyboard input
(`SetCursorPos`, `mouse_event`, `keybd_event`) and polls the screen (GDI `BitBlt` of the region the step changes) until
that region differs from its resting pixels. Coordinates and regions are the ones of the suite's runner
(`runner/src/dashboard.rs`).

- **Latency** is the time from the input to the first screen capture that differs. It includes the compositor (DWM) and
  presentation, so it is quantized to a refresh: **run at 144 Hz** (6.9 ms a frame). At 60 Hz every value is a multiple of
  16.7 ms with a floor near 33 ms and the apps cannot be told apart.
- **CPU** is the process's CPU cycles (`QueryProcessCycleTime`) from the input until 100 ms after the change, in millions
  of cycles. `GetProcessTimes` is not usable: it ticks every 15.6 ms.
- A click presses and releases back to back; the pointer is moved and settled first, so the driver's own delays are not
  in the time. Each step runs 2 warm-ups and 15 measured repeats; the table shows the median (p90) and the CPU median.
- Steps: hover a nav item and an order row, click the compare switch, the Refunded filter, the AMOUNT sort title and the
  export menu, switch to the messages page, type `z` in the search. Scroll, resize and the live switch are not driven yet.
- Differences under one frame (about 7 ms at 144 Hz) are ties. The suite's `wake_lateness` and idle checks are not run.

Not comparable with the in-app `guibench --bench` figures (those stop at the first presented frame, in-process) or with the
runner's compositor figures.

## 2. Reproduce

```powershell
# 1. Rust: rustup with the suite's pin (gui-bench/rust-toolchain.toml, nightly-2026-04-16)
# 2. Build the three apps (6 cores at most, one build at a time)
git clone https://github.com/zortax/gui-bench; $env:CARGO_BUILD_JOBS = 6
cargo build --release   # in gui-bench/apps/egui and gui-bench/apps/gpui-kit
cmake --preset vs2026 -DTESSERA_SOURCE_DIR=<checkout>; cmake --build --preset vs2026-release --target guibench --parallel 6   # in samples/guibench
# 3. 144 Hz (not persisted; a reboot restores it), run, and put it back
python docs/design/perf-native-gpu/set_refresh.py 144
python docs/design/perf-native-gpu/gbdrive.py --name tessera --exe <guibench.exe> --cwd samples/guibench --rows 300 --out results/<run>/tessera-300.json
python docs/design/perf-native-gpu/set_refresh.py 60
python docs/design/perf-native-gpu/render_tables.py results/<run>
```

Run `--name egui` and `--name gpui` the same way (`--cwd` is the app's directory), for `--rows` 30, 300 and 3000. Do not touch
the mouse or keyboard during a run, close other windows, and run one app at a time. `--only a,b` runs a subset of steps,
`--probe` only checks the layout.

## 3. Run 2026-12-07

| | |
|---|---|
| Date | 2026-12-07, about 20:30 to 20:55 (UTC+7) |
| Tessera | `main` at `a5331348c` (includes #1459, `frameTarget` defaults to hybrid), `samples/guibench` release, MSVC, Vulkan |
| egui | `eframe` 0.37.0, wgpu 30.0.1 on Vulkan, RTX 4060 |
| gpui-kit | `gpui-kit` 0.11.0 (Zed's gpui, Direct3D 11) |
| gui-bench | `09e4a1f` (2026-11-29), rustc `nightly-2026-04-16` |
| Machine | RTX 4060 desktop (driver 621.40), Ryzen 5 9600X, Windows 11 (10.0.26300), 1920x1080 at 144 Hz, 100 % scaling |
| Result | all 27 apps x sizes passed the nine-point layout check; one egui repeat of key-search was missed at 30 and at 300 rows |

## 4. Results (2026-12-07)

Each cell is **latency p50 (p90) in ms / CPU in Mcycles**; lower is better. Regenerate with `render_tables.py`.
**30 rows** (p50 (p90) ms / CPU Mcycles)

| Step | tessera | egui | gpui |
|---|---|---|---|
| hover-nav | 14.3 (14.4) / 3.8 | 14.9 (15.0) / 17.7 | 14.3 (21.2) / 15.3 |
| hover-row | 14.2 (14.5) / 6.2 | 14.8 (15.2) / 17.7 | 13.9 (14.4) / 15.0 |
| click-compare | 13.9 (14.2) / 14.5 | 14.4 (14.9) / 19.1 | 14.3 (15.7) / 154.1 |
| click-filter | 14.2 (14.3) / 18.6 | 7.8 (12.3) / 17.8 | 13.9 (15.7) / 134.1 |
| click-sort | 13.6 (13.9) / 15.7 | 14.7 (14.9) / 19.5 | 14.1 (21.0) / 17.0 |
| click-menu | 7.1 (7.1) / 12.4 | 14.4 (14.6) / 18.8 | 14.2 (14.4) / 17.0 |
| page-messages | 13.6 (14.2) / 12.3 | 20.0 (20.7) / 18.2 | 21.0 (27.8) / 19.7 |
| key-search | 7.1 (13.6) / 8.7 | 8.5 (13.6) / 15.9 (14/15) | 13.8 (14.2) / 22.9 |

**300 rows** (p50 (p90) ms / CPU Mcycles)

| Step | tessera | egui | gpui |
|---|---|---|---|
| hover-nav | 14.9 (15.5) / 3.9 | 14.5 (21.2) / 46.7 | 28.2 (28.3) / 55.2 |
| hover-row | 14.8 (15.3) / 6.2 | 14.4 (21.5) / 45.4 | 28.2 (28.4) / 55.5 |
| click-compare | 11.5 (15.7) / 29.0 | 14.7 (15.0) / 48.1 | 28.2 (28.5) / 488.7 |
| click-filter | 14.6 (15.4) / 31.1 | 14.4 (14.7) / 39.5 | 21.2 (21.3) / 461.0 |
| click-sort | 14.0 (16.1) / 32.9 | 14.8 (15.3) / 48.0 | 28.0 (34.3) / 59.0 |
| click-menu | 7.7 (7.9) / 15.0 | 21.3 (22.0) / 47.0 | 28.1 (28.2) / 56.4 |
| page-messages | 14.3 (14.9) / 18.8 | 16.0 (16.8) / 40.9 | 28.1 (34.5) / 61.6 |
| key-search | 7.5 (14.1) / 10.6 | 7.8 (14.4) / 18.5 (14/15) | 21.4 (27.2) / 65.3 |

**3000 rows** (p50 (p90) ms / CPU Mcycles)

| Step | tessera | egui | gpui |
|---|---|---|---|
| hover-nav | 14.2 (14.5) / 6.0 | 42.0 (42.2) / 333.4 | 153.6 (160.1) / 581.4 |
| hover-row | 14.4 (15.1) / 9.0 | 42.0 (42.2) / 338.3 | 153.2 (160.1) / 579.3 |
| click-compare | 13.9 (20.8) / 42.1 | 35.3 (41.5) / 339.1 | 173.7 (188.0) / 1069.3 |
| click-filter | 28.2 (29.2) / 77.9 | 28.2 (33.4) / 262.4 | 132.0 (139.2) / 909.6 |
| click-sort | 34.4 (35.1) / 92.8 | 41.3 (41.7) / 342.1 | 159.6 (160.0) / 583.4 |
| click-menu | 13.9 (14.4) / 45.3 | 68.7 (69.8) / 342.7 | 153.6 (160.0) / 570.0 |
| page-messages | 34.8 (41.6) / 89.5 | 27.8 (28.2) / 218.0 | 118.0 (118.7) / 421.2 |
| key-search | 21.1 (34.8) / 63.7 | 7.2 (14.3) / 36.4 | 160.2 (167.2) / 595.3 |

## 5. Reading the run

- Tessera spends the fewest cycles on every step except `key-search` at 3000 rows, and its hover and menu latency
  stays at one or two frames at 3000 rows.
- `key-search` at 3000 rows is Tessera's weak spot (21 ms, 64 Mc against egui's 7 ms, 36 Mc); filter, sort and the page
  switch also grow with the row count, as the in-app bench showed. This scenario turns windowing off by design
  ([IDIOMS.md](../../../samples/guibench/IDIOMS.md)).
- egui matches Tessera on latency at 300 rows but spends 5 to 50 times the cycles on hovers; gpui-kit is slowest in both.
- Tessera presents on damage only, egui repaints on events, gpui-kit's GPU path is Direct3D 11; the three do not share a
  graphics API, which the numbers do not correct for.

## 6. History

One row per round; add the next below and keep the old ones.

| Date | Tessera commit | Change under test | Results |
|---|---|---|---|
| 2026-12-07 | `a5331348c` | baseline of this harness (after #1459) | `results/2026-12-07-a5331348c/` ([tessera-3000.json](results/2026-12-07-a5331348c/tessera-3000.json) and the rest) |
| 2026-12-08 | `179cf96b3` | after ADR-097 pass skeleton, ParkedRows bound, layout-input reuse | `results/2026-12-08-179cf96b3/` (Windows native: [tessera-3000.json](results/2026-12-08-179cf96b3/tessera-3000.json), rep2, 300 rows) |

## 6b. Run 2026-12-08 (after the compiler/perf PR)

Linux box, `guibench --bench N --bench-only <step>`, 3000 rows, `main_cpu_median_ms` before -> after:

| step | before | after |
|---|---:|---:|
| search | 103.4 | 36.5 |
| filter | 46.0 | 37.2 |
| sort | 30.1 | 28.2 |
| page-messages | unchanged | unchanged |

300 rows: no regression. Windows native Tessera (this driver, 144 Hz, Mcycles p50, 3000 rows): key-search 63.7 -> 29.9 / 28.8 (two runs); hover, filter, menu, page-messages within noise of 2026-12-07; the click-compare and click-sort outliers of the first run did not repeat (second run 42.3 / 91.9 vs baseline 42.1 / 92.8).

Notes: the driver now asks for the US keyboard layout, because an active Vietnamese IME swallowed the typed letters (that was a driver artifact, not a regression). The sort hypothesis (the old engine cache lost on reorder) was refuted: the cache survives (5972 cached layout hits, 39 dirtied); the layout-input keep logic gained about 6% on sort, short of the -25% target. Remaining sort cost is O(N) cache-hit visits, absolute-box collection and `display: contents` wrappers.


## 7. Why the weak steps are slow (profile, 2026-12-07)

Method: `perf record -F 2500 -g --call-graph fp` of `guibench --rows 3000 --bench 150 --bench-only <step>` on
`thnak-server` (GCC 15, `-O3 -g -fno-omit-frame-pointer`, Xeon E5-2680 v4, process pinned to one core with `taskset`),
under fakeland (`--output 1280x800@144 --renderer pixman`, a headless Wayland compositor) at `a5331348c`.
The software rasterizer's threads take about 39 % of the samples and are ignored here; the numbers below are shares of
all samples on the main thread (59 % for search), so read them as proportions. CPU per step on that box (median):
search 121 ms, filter 47 ms, page-messages 51 ms, sort 31 ms, against 56, 18, 20 and 11 ms on the desktop.

| Step | What the in-app counters say | Where the main thread spends it |
|---|---|---|
| search (`z` hides, BackSpace restores 3000 rows) | 14.9k nodes restyled, 15.2k in the layout input, `style_tree_rebuild` 0.75 per frame | layout 24 % (the old engine 17 %, input build 5 %), style sync 13 %, list rebuild 9 % (`apply_list`: `OrderLine::build` 4.6 %, `Node::~Node` 2.6 %), style tree 7.5 % |
| page-messages | 6.4k nodes, `style_tree_rebuild` 0.5, `layout_input_force_all` 0.5 | layout 18 % (retained-tree sync 9 %), style sync 6 %, style tree 4 % |
| filter | 3.3k nodes, 0.33 style-tree rebuilds, 0.83 forced layout inputs | layout 12.6 %, scoped style sync 6.5 % |
| sort | 490 nodes restyled, no rebuild | no style work: layout is 83 % of the main thread (the old engine 6.8 of 14.7 points, layout input 3.5, retained sync 2.1, box collection 1.7) |

Findings:

1. **Structural churn dominates search, filter and page switches.** Hiding or showing the orders destroys or builds every
   row (11 nodes each) and every new node passes through the whole pipeline: build, selector tree, style resolution,
   animation bridge, paint sync, layout input, retained tree, the old engine. About a tenth of all samples are
   `malloc`/`free`; `ComputedStyle::find` by string takes 4 % and a string-keyed hashtable 2.8 %. This is the
   case [ADR-087](../../../decisions/README.md) (dormant subtrees, windowed `.map`) and the typed style ids of
   ADR-085/086 are written for; the scenario turns windowing off by design. egui wins `key-search` because an
   immediate-mode UI does not keep hidden rows.
2. **Sort does no style work, and the old engine's cache survives it; the cost is O(N) visits.** The first reading of the profile
   (the old engine recomputing the flex basis of every moved row) was wrong. Counters fed by the old engine's own `Event::NodeLayout` hook
   and by the retained-tree sync (`tests/unit/layout_retained_cache_tests.cpp`) show, per frame of the sort probe at
   3000 rows: 318 nodes laid out, 174 measured, **5972 served from the layout cache and 6031 from the measure cache**,
   and only **39 nodes dirtied**. Reversing 300 or 1200 keyed rows dirties only the container; editing 20 rows dirties
   exactly their 60 text cells. What remains is linear work on a mostly clean tree: `fill_layout_input` rebuilds about
   9.4k nodes of input per frame, the box list is collected in full after a reorder, and the old engine's
   `cleanupContentsNodesRecursively` walks the whole tree.

3. **A frame that changes structure is still partly whole-tree.** `style_tree_rebuild` and `layout_input_force_all`
   are not zero on search, filter and page switches (structure-journal work, ADR-084, landed but does not cover these
   shapes yet), so their cost scales with all 33k nodes, not with the 3k that changed.

Recipe (fakeland builds from `zortax/fakeland` with `RUSTC_BOOTSTRAP=1`, `RUSTFLAGS=-L <dir with a libgbm.so link>`, `cargo build --release -p fakeland-cli`):

```sh
cd samples/guibench   # build/prof: cmake -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS=-g -fno-omit-frame-pointer" -DTESSERA_SOURCE_DIR=<checkout>
fakeland serve --output 1280x800@144 --renderer pixman --exit-with-app -- sh -c 'sudo env WAYLAND_DISPLAY=$WAYLAND_DISPLAY XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR \
  perf record -F 2500 -g --call-graph fp -o /tmp/np.data -- taskset -c 2 ./build/prof/guibench --rows 3000 --bench 150 --bench-only search > /tmp/app.out 2>&1'
sudo perf report -i /tmp/np.data --children --percent-limit 1.2 --stdio -g none --sort symbol --comm guibench
```

The app output goes to a file because fakeland does not forward it. The raw data stayed on the box (`/tmp/np-*.data`).

## 8. Files

| File | What |
|---|---|
| [`gbdrive.py`](gbdrive.py) | the driver: launches an app, sends input, measures latency and CPU cycles, writes one JSON |
| [`set_refresh.py`](set_refresh.py) | sets the primary display's refresh rate without saving it (`set_refresh.py 144`; without an argument it prints the mode) |
| [`render_tables.py`](render_tables.py) | renders the tables of a results directory |
| `results/<date>-<commit>/<app>-<rows>.json` | raw medians, p90, minimum and success counts of every step of a run |
