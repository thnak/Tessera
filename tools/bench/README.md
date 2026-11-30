# Tessera vs Qt benchmark harness

Slice 1 of the harness described in [docs/design/benchmark-vs-qt.md](../../docs/design/benchmark-vs-qt.md)
(fairness rules, what is recorded, caveats). Everything here is stdlib-only Python 3 plus two small
Qt Quick apps; nothing touches the Tessera runtime.

| Path | Purpose |
| --- | --- |
| `size.py` | raw / stripped-equivalent bytes, imported DLLs, deployed-folder sum, gzip -9 |
| `sample_process.py` | spawn a command, sample RSS / private bytes / CPU every 100 ms, VRAM best effort |
| `linux_heap/` | `LD_PRELOAD` malloc profiler (`heap.c`) + `report.py`: live and peak heap by call stack, for hosts without valgrind; see [performance-findings.md](../../docs/design/performance-findings.md) 3.4c |
| `linux_sampler/` | `LD_PRELOAD` SIGPROF sampler + `report.py` (addr2line, self/inclusive %) for hosts without `perf`; see [performance-findings.md](../../docs/design/performance-findings.md) |
| `qt/hello`, `qt/list1000` | Qt Quick reference apps (time to first frame, frame-time percentiles) |
| `tessera/hello`, `tessera/list1000` | Tessera twins of the Qt apps, same flags and JSON schema (slice 2) |

Results are never committed. Write them under `build/` (git-ignored) or a scratch directory.

## Size

```powershell
# Tessera: release build; the vs2026 preset links the MSVC runtime statically (TESSERA_STATIC_RUNTIME=ON)
cmake --preset vs2026
cmake --build --preset vs2026-release
python tools/bench/size.py build/vs2026/tools/poc/batched2d/Release/batched2d_poc.exe --out size-tessera.json

# Qt: build the reference app, deploy the minimum runtime next to it, then size the folder
cmake -S tools/bench/qt -B build/bench-qt -G "Visual Studio 18 2026" -A x64 `
      -DCMAKE_PREFIX_PATH=C:/Qt-spike/6.8.3/msvc2022_64
cmake --build build/bench-qt --config Release
mkdir build/bench-qt/dist/hello; copy build/bench-qt/hello/Release/qt_hello.exe build/bench-qt/dist/hello/
C:/Qt-spike/6.8.3/msvc2022_64/bin/windeployqt.exe --release --qmldir tools/bench/qt/hello build/bench-qt/dist/hello/qt_hello.exe
python tools/bench/size.py --dir build/bench-qt/dist/hello --exe qt_hello.exe --out size-qt-hello.json
```

A Wasm module is sized with `--wasm app.wasm` (custom sections count as strippable). The PE import
table is parsed in pure Python; `--dumpbin` adds `dumpbin /dependents` output when it is on PATH
(it is not on PATH in a plain shell; use a Developer prompt). The Qt deployed folder holds the Qt
DLLs, the platform plugin, QML modules and translations (`.qm`); the VC runtime DLLs are reported as
"system" and are not bundled unless `--compiler-runtime` is passed to windeployqt.

Two binaries are comparable only with the same runtime policy: Tessera's static runtime against
Qt's dynamic one understates Qt's exe and ignores the redistributable.

## Process sampling

```powershell
python tools/bench/sample_process.py --out run.json --cwd build/bench-qt/dist/hello -- qt_hello.exe --frames 300
python tools/bench/sample_process.py --no-vram --timeout 30 -- some_app.exe
```

`summary` carries peak and median working set, peak private bytes, CPU seconds, time to first stdout
line and VRAM. `app_json` is the last stdout line that parses as JSON (the Qt apps print one at
exit, so for them time to first output is the end of the run; use `app_json.first_frame_*`). Only
the spawned pid is sampled, not its children.

VRAM on Windows comes from the "GPU Process Memory" performance counters (no admin), falling back to
`nvidia-smi --query-compute-apps` (compute processes only under WDDM, so usually null for graphics
apps) and finally null. DXGI `QueryVideoMemoryInfo` only reports the calling process, so it is not
usable from the sampler; an in-process reporter is planned (design note, slice 3).

## Qt reference apps

`qt_hello` shows a label and a rotating rectangle; `qt_list1000` scrolls a 1000-row `ListView` by
8 px per frame (wrapping). Both take `--frames N` (measured frames, default 300) and `--warmup W`
(default 10), exit after N frames and print one JSON line:

```json
{"app":"qt-hello","qt":"6.8.3","rhi":"d3d11","first_frame_ms_since_main":257.9,"first_frame_ms_since_process_start":270.8,"frames":300,"warmup":10,"frame_ms":{"mean":15.4,"p50":16.0,"p95":16.5,"p99":22.6,"max":82.2}}
```

`first_frame_ms_since_process_start` uses the kernel process creation time (Windows only, else null).
Frame times are `frameSwapped` intervals stamped on the render thread, so with vsync they show
pacing, not cost; read CPU seconds from the sampler for cost. Select a backend with
`QSG_RHI_BACKEND=vulkan|d3d11|d3d12` (default d3d11 on Windows).

## Tessera twins

`tessera_bench_hello` and `tessera_bench_list1000` are built with the windowed samples
(`TESSERA_BUILD_POC`, Vulkan; `cmake --build --preset vs2026-release --target tessera_bench_list1000`).
Flags: `--frames N` (measured frames, default 300), `--bench-out FILE` (default `-`, stdout),
`--vsync 0|1`, `--hidden`, `--font PATH`. The JSON line has the Qt keys
(`first_frame_ms_since_main`, `first_frame_ms_since_process_start`, `frames`, `warmup`, `frame_ms`)
plus `painted`, `presented`, `idle_waits`, `process_memory` and `gpu_memory` (RHI allocator bytes
by category). Intervals are present-to-present, taken after the present call returned. The list is
not virtualized, unlike Qt's `ListView` (see the design note). `samples/gallery` accepts the same
`--bench-out`; its `--frames N` is the total forced frames.

```powershell
python tools/bench/sample_process.py --out run.json -- build/vs2026/tools/bench/tessera/Release/tessera_bench_list1000.exe --frames 300
```

The kit is `msvc2022_64` built with the VS 2026 toolset (MSVC 14.52); see the design note for the
compatibility result.
