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

## First run (2026-12-04, 30 rows, one iteration, this box)

Linux GCC on the 28-thread Xeon E5-2680 v4 (governor `schedutil`), Mesa lavapipe for the app and
fakeland's Pixman renderer, 1280x800 at 144 Hz, `--repeats 10 --op-repeats 2 --iterations 1`. Every step of
the `app` scenario ran (the scrolls are skipped at 30 rows: the rows are shorter than the scroll), and the
runner's layout check against the spec passed. Response time, input to presented frame, p50:

| Step | ms | Step | ms |
| --- | --- | --- | --- |
| hover-nav | 20.6 | key-search | 24.2 |
| hover-row | 20.6 | key-type | 20.7 |
| click-compare | 27.7 | page-messages | 41.6 |
| click-menu | 27.7 | page-overview | 31.1 |
| click-filter | 34.6 | startup (content) | 383 |
| click-sort | 38.1 | idle | 82 CPU ms/s, 976 wakeups/s |

These are a first look, not results to quote: one iteration, one size, a software renderer, and a host that
the runner flags as disturbed on some attempts. The sizes that matter (300 to 3,000 rows) are not run yet.
Two things the numbers already point at: a hover takes 20 ms from input to commit-to-present although a
refresh is 6.9 ms (the input-to-commit part alone is 16 ms), and an idle app wakes about 1,000 times a second.
