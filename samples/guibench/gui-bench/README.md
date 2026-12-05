# Tessera in gui-bench

Runs `samples/guibench` under [gui-bench](https://github.com/zortax/gui-bench) (the Rust GUI suite this sample ports
the `app` scenario of) and its compositor [fakeland](https://github.com/zortax/fakeland). Nothing here changes
the sample; it is the adapter the suite needs: an app directory `apps/tessera` whose binary `tessera-bench`
starts `guibench` with the runner's `--scenario app --rows N`, and a patch that registers it.

| File | What |
| --- | --- |
| `Cargo.toml`, `build.rs`, `src/main.rs` | the crate `apps/tessera`: `build.rs` builds `samples/guibench` of the checkout in `TESSERA_DIR` (default `../../../Tessera`) with its `release` preset, `main.rs` replaces itself with `build/release/guibench` started from the project root |
| `gui-bench-tessera.patch` | for the gui-bench checkout: the `tessera` entry of `runner/src/frameworks.rs` (not a default framework; the parts built by hand are its `flags`, from [IDIOMS.md](../IDIOMS.md)), the Tessera revision in `run.json`, and `tessera` in the `justfile` app list |

## Setup (Linux box, no `rustup`)

```sh
mkdir ~/gbx && cd ~/gbx
git clone https://github.com/zortax/gui-bench && git clone https://github.com/zortax/fakeland
git clone https://github.com/thnak/Tessera
cp -r Tessera/samples/guibench/gui-bench gui-bench/apps/tessera
(cd gui-bench && git apply apps/tessera/gui-bench-tessera.patch)
# both repos pin a nightly toolchain; on a stable rustc this builds them:
export RUSTC_BOOTSTRAP=1
# fakeland links libgbm: with only libgbm1 installed, point the linker at it (no package changes)
mkdir -p ~/gbx/lib && ln -sf /usr/lib/x86_64-linux-gnu/libgbm.so.1 ~/gbx/lib/libgbm.so
(cd fakeland && RUSTFLAGS="-L $HOME/gbx/lib" cargo build --release)
(cd gui-bench/apps/tessera && cargo build --release)            # builds guibench with CMake first
(cd gui-bench/runner && RUSTFLAGS="-L $HOME/gbx/lib" cargo build --release)
```

The runner depends on fakeland through git (`branch = "main"`) and builds its own copy; the checkout beside it
only supplies the `fakeland` command for debugging (`fakeland serve`, `fakeland ctl shot`/`move`) and the
revision in `run.json`. Nothing is installed. Run one matrix at a time on an idle machine:

```sh
cd gui-bench
./runner/target/release/gui-bench --scenarios app --frameworks tessera --rows 30,300,1000,3000 --out /tmp/run
```

`--scenarios app` matters: the `list` scenario (virtual list) is not part of this sample and exits with status 2.

## Results (2026-12-05, 30 to 3,000 rows, one iteration, this box)

Linux GCC on the 28-thread Xeon E5-2680 v4 (governor `schedutil`), Mesa lavapipe for the app and
fakeland's Pixman renderer, 1280x800 at 144 Hz, the runner's default repeats, `--iterations 1`. Every step of
the `app` scenario ran at every size (the two scrolls are skipped at 30 rows: the rows are shorter than the
scroll), no step was over budget, and the runner's layout check against the spec passed. The rows are real,
non-virtualized elements, as the spec asks (`windowing="off"`, see [IDIOMS.md](../IDIOMS.md)).

Response time, input to presented frame, p50 in ms:

| Step | 30 rows | 300 | 1,000 | 3,000 |
| --- | --- | --- | --- | --- |
| hover-nav | 19.6 | 20.6 | 20.6 | 26.0 |
| hover-row | 20.1 | 20.6 | 21.3 | 26.3 |
| click-compare | 27.1 | 33.0 | 38.1 | 60.5 |
| click-menu | 27.1 | 31.1 | 34.0 | 54.2 |
| click-filter | 35.0 | 45.0 | 74.0 | 137 |
| click-sort | 35.0 | 45.8 | 67.8 | 116 |
| key-search | 26.5 | 37.1 | 75.1 | 141 |
| key-type | 20.1 | 26.0 | 36.1 | 90.4 |
| page-messages | 35.5 | 42.1 | 67.2 | 102 |
| page-overview | 30.2 | 42.8 | 59.2 | 101 |
| startup (content) | 389 | 482 | 567 | 935 |
| elements (runner's count) | 558 | 3528 | 11228 | 33228 |

Live switch (100 ms timer and spinner), resize and scroll:

| | 30 rows | 300 | 1,000 | 3,000 |
| --- | --- | --- | --- | --- |
| live, fps | 117 | 114 | 111 | 98.8 |
| resize, configure to commit p95 ms | 13.1 | 17.7 | 29.4 | 70.2 |
| scroll (finger), fps | - | 65.9 | 46.6 | 27.2 |
| fling, fps | - | 62.4 | 43.0 | 28.0 |

Read these as a first look, not as results to quote: one iteration, a software renderer, and a host the
runner flags as disturbed on some attempts. **Every step is marked invalid by the runner** because its
`wake_lateness` check fails (a few of about 800 output wakes are later than 2 ms; the governor is
`schedutil` on a shared box). What they show:

- Work that does not touch the table stays near the 30-row figure; filter, sort, search and page switches
  grow with the row count (about 40 us per row per operation, 117 to 141 ms at 3,000 rows). Windowing
  (ADR-087, the default for a `.map`) is the designed answer and this scenario turns it off.
- A hover takes about 20 ms from input to commit-to-present although a refresh is 6.9 ms. It is not the
  pacer (`max_fps` 0 gives 1/144 s) and not FIFO presentation (`--no-vsync` gives the same 15.5 ms
  input-to-commit); the UI thread spends about 1 ms and the rest is the llvmpipe rasterizer's 28
  threads, so on a GPU it would differ. Not yet broken down by stage.
- The idle figures (about 800 wakeups/s and 70 CPU ms/s) are totals since launch divided by the 3 s window,
  so startup dominates them: a 12 s window reads 146 wakeups/s and 15 CPU ms/s, and a per-thread count of the
  running app finds nothing above 2 wakeups/s. (Before the AT-SPI worker parked on its socket the same
  count found about 255 wakeups/s from that thread.)

## Against gpui (`gpui-kit`, `gpui-kit-tuned`)

The same runner, box and settings as above, run on the suite's gpui app (`gpui-kit` 0.11, which wraps
Zed's gpui; `tuned` embeds the stable views as cached views). Its orders table also holds real,
non-virtualized rows. Built with the suite's pinned nightly (`nightly-2026-04-16`), unpacked into a private
prefix; the app needs `RUST_FONTCONFIG_DLOPEN=1` where the fontconfig headers are missing and a private
`libxkbcommon-x11.so` symlink on the linker path, as `libgbm` above. One iteration each, every
measurement marked invalid by the same wake-lateness check, a software renderer for both. Each cell is
**Tessera / gpui-kit / gpui-kit-tuned**; response time is total p50 in ms.

| Step | 30 rows | 300 | 1000 | 3000 |
| --- | --- | --- | --- | --- |
| hover-nav | 19.6 / 35.1 / 21.4 | 20.6 / 70.0 / 20.1 | 20.6 / 114 / 26.1 | 26.0 / 311 / 39.9 |
| hover-row | 20.1 / 34.5 / 33.4 | 20.6 / 70.2 / 67.9 | 21.3 / 116 / 112 | 26.3 / 643 / 313 |
| click-compare | 27.1 / 33.8 / 33.7 | 33.0 / 50.1 / 68.8 | 38.1 / 210 / 159 | 60.5 / 593 / 311 |
| click-menu | 27.1 / 35.8 / 30.6 | 31.1 / 70.8 / 69.7 | 34.0 / 120 / 135 | 54.2 / 322 / 318 |
| click-filter | 35.0 / 33.4 / 28.9 | 45.0 / 48.8 / 67.8 | 74.0 / 116 / 154 | 137 / 467 / 294 |
| click-sort | 35.0 / 34.6 / 32.4 | 45.8 / 70.3 / 67.7 | 67.8 / 116 / 117 | 116 / 339 / 324 |
| key-search | 26.5 / 20.1 / 21.6 | 37.1 / 58.9 / 55.4 | 75.1 / 108 / 118 | 141 / 301 / 219 |
| key-type | 20.1 / 24.1 / 20.1 | 26.0 / 54.1 / 54.7 | 36.1 / 96.2 / 145 | 90.4 / 116 / 120 |
| page-messages | 35.5 / 33.0 / 26.9 | 42.1 / 73.7 / 81.2 | 67.2 / 121 / 224 | 102 / 309 / 308 |
| page-overview | 30.2 / 29.7 / 28.9 | 42.8 / 81.4 / 80.1 | 59.2 / 114 / 219 | 101 / 310 / 310 |

| | 30 rows | 300 | 1000 | 3000 |
| --- | --- | --- | --- | --- |
| live switch, fps | 117 / 37.0 / 39.8 | 114 / 24.8 / 46.0 | 111 / 8.9 / 42.4 | 98.8 / 3.1 / 27.7 |
| resize, configure to commit p95 ms | 13.1 / 34.8 / 29.4 | 17.7 / 73.7 / 76.0 | 29.4 / 231 / 265 | 70.2 / 651 / 680 |
| scroll (finger), fps | - / - / - | 65.9 / 21.3 / 22.0 | 46.6 / 7.4 / 7.0 | 27.2 / 3.0 / 2.6 |
| fling, fps | - / - / - | 62.4 / 28.2 / 29.4 | 43.0 / 8.8 / 11.3 | 28.0 / 2.9 / 2.8 |
| threads | 62.0 / 152 / 152 | 62.0 / 153 / 153 | 62.0 / 153 / 153 | 62.0 / 153 / 153 |
| peak RSS, MB | 181 / 217 / 219 | 194 / 233 / 232 | 224 / 283 / 282 | 307 / 427 / 427 |

What stands out, with the caveats above:

- At 30 rows the three are close on the table-touching steps; Tessera is ahead on hover and the live switch.
- gpui-kit's cost grows with the row count on nearly every step, including hover and the live timer
  (hover 311 to 643 ms and 3 fps live at 3,000 rows), where Tessera's stay at 26 ms and 99 fps. `tuned` removes
  most of that for hover-nav and the live switch (40 ms, 28 fps at 3,000 rows) and not for the steps that
  change the table, which cost the same in all three.
- Filter, sort, search and page switches scale with the rows in every framework; Tessera is 1.5 to 3 times
  faster than gpui-kit at 1,000 to 3,000 rows. Resize at 3,000 rows is 70 ms against 650 ms.
- Threads: the runner's `threads_max` is 62 for Tessera and 153 for gpui-kit. By name, Tessera has 28
  llvmpipe workers, 33 app/driver threads and one more; gpui-kit has two llvmpipe pools of 28 (56), 28
  `Worker` threads, 59 of its own and a few for D-Bus and async I/O. All but a handful sleep: an idle
  gpui-kit process wakes about 7 times a second against about 32 for Tessera (see the remaining
  wakeups below). Most of the gap is lavapipe's per-device thread pool, which a GPU would not have.

- Memory: peak RSS over the steps of a run is 181 MB (Tessera) against 217 MB (gpui-kit) at 30 rows and 307 against
  427 MB at 3,000, about 42 KB per row against 71 KB (slope between those two sizes). RSS includes the lavapipe
  rasterizer that runs inside the process, so the absolute figures are higher than on a GPU, and the runner's GPU
  memory reads 0 on a software Vulkan device. Repeat runs of Tessera differ by 1 to 3 MB.

The remaining idle wakeups of Tessera are the window thread parking in 50 ms slices (`hal::wait_for_events_until`,
kept so a stop from another thread is noticed within 50 ms) and the AT-SPI worker's 250 ms park. The appearance-portal
worker used to add another 20 a second and now parks until `stop` interrupts it.
