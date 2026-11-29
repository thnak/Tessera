# Benchmark: Tessera vs Qt

Status: slice 1 landed (harness only). Tessera-side instrumentation is slices 2 and 3 below.
Tooling: [`tools/bench/`](../../tools/bench/README.md).

The owner wants a defensible comparison of Tessera and Qt Quick on build size, performance, RAM and
VRAM. This note fixes the rules before any number is published, so the harness cannot drift toward
the answer we would like.

## Fairness rules

1. **Same scene, same pixels.** One scene per scenario (hello; 1000-row scrolling list), same
   window size (800x600), same row content and fixed pixel scroll step per frame, same display.
2. **Release builds both sides**, optimizations on, asserts off, no debugger, no profiler attached.
   Tessera: `vs2026-release`. Qt: `windeployqt --release`.
3. **Equal graphics backend where possible.** Qt Quick on Windows defaults to Direct3D 11; Tessera
   is Vulkan. Run Qt with `QSG_RHI_BACKEND=vulkan` as well and report both; never mix a Qt D3D11
   figure with a Tessera Vulkan one without saying so.
4. **Same machine, same power plan, AC power, nothing else running.** The reference box is the
   Windows desktop (RTX 4060). Record CPU, GPU, driver, OS build, display refresh rate.
5. **Cold and warm.** Report the first launch after a reboot separately from the median of at
   least five warm launches. Report median and min/max, not a best run.
6. **Vsync stated.** Frame-time percentiles under vsync measure pacing, not cost. The cost
   comparison is CPU seconds per frame (sampler) and frame time with vsync off, reported separately.
7. **Size means shipped size.** Deployed folder (exe plus every DLL, plugin, QML module and asset
   needed to run on a clean machine), raw and gzip -9. Static versus dynamic runtime stated;
   Qt's folder excludes the VC redistributable unless `--compiler-runtime` is used, so footnote it.
8. **Same measurement tool.** Both apps run under `sample_process.py` unchanged; the app's own
   counters supplement it and never replace it.
9. **Toolchain parity.** Same compiler family and runtime policy; differences are recorded, not hidden.

## What to record

| Axis | Metric | Source |
| --- | --- | --- |
| Size | exe raw / stripped-equivalent / gzip; DLL list; deployed folder total; gzip -9 of folder; Wasm size | `size.py` |
| Startup | time to first presented frame since process creation; time to first stdout line | app JSON, `sample_process.py` |
| Frame time | mean, p50, p95, p99, max over N frames after warmup | app JSON |
| CPU | CPU seconds over the run; seconds per frame | `sample_process.py` |
| RAM | peak and median working set, peak private bytes | `sample_process.py` |
| VRAM | peak dedicated and shared GPU memory of the process | PDH counters, later in-process reporter |
| Idle | CPU seconds and presents over 10 s of a static scene (Tessera must show zero presents) | slice 2 |

Also record the exact command line, git SHA, Qt version, run count, and the raw JSON files (kept out
of git).

## Caveats

- **Pre-alpha.** Tessera is pre-alpha; a number is a snapshot, not a claim about the product.
- **Null-RHI numbers are not comparable.** The null backend and CPU-canvas paths measure the engine
  with no GPU work; they must never be put beside Qt's GPU-presented frames.
- **Narrow claims only.** State the scenario, build, machine and date with every figure. No
  "X is N times faster than Qt"; say "in scenario S on machine M, build B, ...".
- **Feature gap.** Qt ships accessibility, text shaping, IME and styles that Tessera is still
  building. Size and RAM comparisons favor the smaller feature set; say so beside the table.
- **Hello is not an app.** Startup and size of hello measure fixed costs; the list scenario is the
  first one that exercises layout, scrolling and glyph batching.
- **Measured artifacts.** Qt frame times come from `frameSwapped`, which on D3D11 is after Present
  returns; Tessera's first-present stat must be taken at the same point (queue submit and present
  call returned) or the gap documented.
- **VRAM accounting** under WDDM is driver-reported and includes driver overhead. The PDH counter
  can lag the allocation by a sample. `nvidia-smi` does not list WDDM graphics processes, and DXGI
  `QueryVideoMemoryInfo` only answers for the calling process; hence the in-process reporter.
- **Sampling** is 100 ms for process counters (about 4 Hz for VRAM), so sub-100 ms peaks can be missed;
  the working-set peak uses the OS peak counter.

## Slice 1 smoke run (not golden)

First run of the harness on the dev box (Windows desktop, RTX 4060, Qt 6.8.3 msvc2022_64 built with
the VS 2026 toolset, D3D11, 800x600, 300 frames, three runs, vsync on). Recorded once to prove the
tools work; do not treat as results.

| Scenario | First frame since process start | Frame p50 / p99 | Peak working set | CPU s | Peak VRAM (PDH) |
| --- | --- | --- | --- | --- | --- |
| qt hello | 267 to 411 ms | 16.0 / 18.6 to 33.2 ms | 70 to 75 MB | 0.53 to 0.61 | 14.6 MB dedicated |
| qt list1000 | 570 to 1955 ms | 5.57 / 5.7 ms | 72 to 77 MB | 0.61 to 0.78 | 14.8 MB dedicated |

The hello animation advanced at 60 Hz while list1000 followed the display (about 180 Hz); the two
are therefore not comparable with each other, only with the same scenario elsewhere. Deployed
hello folder (`windeployqt --release --qmldir`): 80 files, 89.6 MB, 35.5 MB as gzip -9; the exe is
25 KB and imports Qt6Quick, Qt6Gui and Qt6Core.

Qt kit and toolchain: the `msvc2022_64` kit configured and built cleanly with generator
"Visual Studio 18 2026" (MSVC 14.52). The 14.x toolsets are binary compatible, so no toolchain
override was needed. Only VS 2026 is installed on the box, so the VS 2022 generator is unavailable.
There is no static Qt, so Qt's size is always the dynamic deployed folder.

## Next slices

1. **Slice 1 (this note):** `size.py`, `sample_process.py`, Qt hello and list1000 apps.
2. **Slice 2: first-present stats JSON.** An opt-in flag on the Tessera window driver prints one
   JSON line: time to first present since process creation, frame-time percentiles over N
   frames, presents, and idle presents. Matching Tessera hello and 1000-row scrolling list scenes.
3. **Slice 3: VRAM reporter (landed).** `rhi::DeviceMemoryStats::heaps` (RHI 1.23): per-heap usage
   and OS budget from `VK_EXT_memory_budget` through `vmaGetHeapBudgets`, with `driver_reported`
   false when only VMA's estimate exists (lavapipe). Surfaced as `gpu.heap.<n>.*` gauges and `gpu.heapN`
   lines in `format_memory_report`; never a deterministic budget row. The Vulkan heap numbers are
   what the driver says this process uses, the same quantity DXGI `QueryVideoMemoryInfo` reports on
   Windows, so DXGI is not needed. The Qt apps keep PDH for both sides.
4. **Slice 4:** a driver script that runs both sides N times, writes raw JSON under `build/`, and
   renders the comparison table with the caveats above.
