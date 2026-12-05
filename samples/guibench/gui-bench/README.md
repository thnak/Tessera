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
