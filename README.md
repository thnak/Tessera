<p align="center"><img src="docs/images/tessera-icon.svg" alt="Tessera icon" width="96" height="96"></p>

# Tessera

[![Windows](https://github.com/thnak/Tessera/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/thnak/Tessera/actions/workflows/windows.yml)
[![Linux](https://github.com/thnak/Tessera/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/thnak/Tessera/actions/workflows/linux.yml)
[![WebGPU](https://github.com/thnak/Tessera/actions/workflows/webgpu.yml/badge.svg?branch=main)](https://github.com/thnak/Tessera/actions/workflows/webgpu.yml)

Windows, Linux and WebGPU are the gating CI lanes. macOS, Android and iOS run nightly and are
advisory ([V1 platform scope](AGENTS.md#v1-platform-scope-and-ci-policy)).

A high-performance C++ UI framework. You write **JSX/React syntax**, a compiler turns it into
**native C++**, and the app is drawn by Tessera's own renderer: **Vulkan 1.3** natively, **WebGPU
(Wasm)** for an emulator-free preview in the browser. Rendering is deterministic and headless-capable,
so an AI agent or a CI job can diff screenshots. Production apps carry no JavaScript or React runtime.

## Why Tessera

JSX/CSS authoring, native C++ output, one renderer on Windows, Linux and the browser, and output a machine can diff.
Legend: ✅ on `main` with evidence, 🚧 partial, ⬜ planned.

### Demo: Voyage, a travel planner

[Voyage](https://github.com/thnak/TesseraMvp/tree/main/tessera) is a complete sample app that lives in its own repository and
uses Tessera from outside: written in TSX, compiled to C++, no browser and no JavaScript at run time. It has routes, six
destinations with layered photo scenes, day-by-day journeys with maps, a trip planner whose saved trips persist, and light,
dark and high-contrast themes with a palette per destination. The interface is in Vietnamese. Every image below was rendered by
the engine itself on Mesa lavapipe (software Vulkan), not mocked up. So far it has been built and run on Linux only.

![Voyage: explore, a destination, its journey, planning a trip, dark theme](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/voyage.png)

*A scripted session, recorded frame by frame.* Reproduce with `tools/shots.sh`, see the
[Voyage README](https://github.com/thnak/TesseraMvp/blob/main/tessera/README.md) (Vietnamese).

| | |
|---|---|
| ![explore](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/explore.png) | ![destination](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/destination.png) |
| [Explore](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/explore.png): pick a month, a budget and an interest. | [Destination](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/destination.png): place name set behind the mountains. |
| ![journey](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/journey.png) | ![saved trip, dark theme](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/trip-dark.png) |
| [Journey](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/journey.png): the route day by day. | [Saved trip](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/trip-dark.png): countdown, plan and spending, dark theme. |

Place photos in these captures keep their authors' CC0, CC BY or CC BY-SA licences; authors and licences are listed in
[`photos.ts`](https://github.com/thnak/TesseraMvp/blob/main/src/data/photos.ts). Route data © OpenStreetMap contributors (ODbL).

Icons and typography: [component gallery](docs/images/demo/gallery-widgets.png) (Tabs, IconButton, Chip, Banner, EmptyState).

### Goals and evidence

| | Goal | Evidence |
|---|---|---|
| ✅ | TSX → IR → C++; no JS or React runtime in production | [`src/compiler/`](src/compiler), [IR spec](docs/specs/ir-v1.md), generated `Base<Self>` + developer class ([ADR-040](decisions/ADR-040-generated-base-and-developer-class.md)) |
| ✅ | One engine, thin RHI: Vulkan 1.3, WebGPU (Wasm), null | [`src/rendering/`](src/rendering), gating lanes [Windows](.github/workflows/windows.yml), [Linux](.github/workflows/linux.yml), [WebGPU](.github/workflows/webgpu.yml) |
| ✅ | Static screen = zero presents; redraw on damage only | [`tests/unit/app_idle_tests.cpp`](tests/unit/app_idle_tests.cpp), [dirty rendering](docs/design/dirty-rendering.md) |
| ✅ | Deterministic pixels, diffable by CI or an agent | 312 committed golden PNGs in [`tests/golden/`](tests/golden), software Vulkan (Mesa lavapipe) |
| ✅ | Preview = the same C++ engine in Wasm + WebGPU | [`designer/web`](designer/web), [design](docs/design/designer.md); gallery Wasm gzip ≤ 2.66 MB budget, 2,583,484 B measured on CI 2026-12-09 ([`tools/web_budgets.json`](tools/web_budgets.json)) |
| ✅ | CSS-compatible engine: layers, media, `@supports`, `var()`, transitions, keyframes, flexbox and grid contexts | [`src/ui/style/`](src/ui/style), [stylesheet spec](docs/specs/stylesheet-v1.md) |
| 🚧 | Component library | 161 TSX files in [`packages/tessera-ui`](packages/tessera-ui); catalogue in [`docs/design/component-catalogue/`](docs/design/component-catalogue/README.md) |
| 🚧 | Windows + Linux V1; accessibility (UIA, AT-SPI) | bridges exist, not installed in a host yet |
| ⬜ | macOS (Metal), Android, iOS | post-V1 ([ADR-053](decisions/ADR-053-native-metal-backend.md)) |

Project size on `main`: 130 ADRs, 1,427 test sources, ~410 k lines under `src/` and `include/`.

### Measured: native GPU, Windows

[`docs/design/perf-native-gpu/`](docs/design/perf-native-gpu/README.md): the [gui-bench](https://github.com/zortax/gui-bench)
dashboard, real mouse and keyboard input, 3000 rows. Cell = input-to-pixel latency p50 (ms) / process CPU (Mcycles); lower is better.
Run 2026-12-07, Tessera `a5331348c`, RTX 4060, Ryzen 5 9600X, 144 Hz; raw JSON in `results/`.

| Step | Tessera | egui 0.37 (wgpu, Vulkan) | gpui-kit 0.11 (D3D11) |
|---|---|---|---|
| hover nav item | **14.2** / **6.0** | 42.0 / 333.4 | 153.6 / 581.4 |
| hover order row | **14.4** / **9.0** | 42.0 / 338.3 | 153.2 / 579.3 |
| click menu | **13.9** / **45.3** | 68.7 / 342.7 | 153.6 / 570.0 |
| click sort | **34.4** / **92.8** | 41.3 / 342.1 | 159.6 / 583.4 |
| key search | 21.1 / 63.7 | **7.2** / **36.4** | 160.2 / 595.3 |
| page switch | 34.8 / 89.5 | **27.8** / **218.0** | 118.0 / 421.2 |

Tessera is not best on every step: type-to-search and the page switch at 3000 rows lag egui (windowing is off in this
scenario by design). A 2026-12-08 round cut Tessera's key-search CPU from 63.7 to about 29 Mcycles. The three apps use
different graphics APIs, which the numbers do not correct for. A Qt Quick harness with fairness rules exists
([`benchmark-vs-qt.md`](docs/design/benchmark-vs-qt.md)); its first run is a smoke test, not a published result.

### Demo (committed goldens)

| Light | Dark | High contrast | RTL |
|---|---|---|---|
| ![light](tests/golden/gallery/light_none.png) | ![dark](tests/golden/gallery/dark_none.png) | ![high contrast](tests/golden/gallery/high_contrast_none.png) | ![rtl](tests/golden/gallery/rtl.png) |

More: [`docs/images/`](docs/images) (click demo before/after, startup), [`samples/`](samples) (gallery, notes, dashboard, motion, guibench).

### Comparison

Architecture only, from public documentation of each project; verify before relying on it.

| | JS engine ships in the app | JSX authoring | Own renderer (no browser, no OS widgets) | Retained scene | Production-ready today |
|---|---|---|---|---|---|
| **Tessera** | ❌ | ✅ | ✅ | ✅ | ❌ pre-alpha |
| Qt Quick | ✅ (QML) | ❌ | ✅ | ✅ | ✅ |
| Flutter | ❌ | ❌ | ✅ | ✅ | ✅ |
| Slint | ❌ | ❌ | ✅ | ✅ | ✅ |
| egui / Dear ImGui | ❌ | ❌ | ✅ | ❌ immediate | ✅ |
| Electron / Tauri | ✅ | ✅ | ❌ browser | ✅ | ✅ |
| React Native | ✅ | ✅ | ❌ OS widgets | ✅ | ✅ |

Gaps today: no macOS, Android or iOS in V1; a far smaller component set and ecosystem than Qt or Flutter; accessibility bridges not
yet hosted. Tessera fits a team that wants React/CSS authoring, a native C++ result and pixel-testable output.

## Status

**Pre-alpha.** Milestones M1 (core runtime) and M2 (compiler and animation) are feature complete on `main`;
what is left in them is split into small follow-up issues. Work now moves through M3 to M7 (see the
[V1 milestones](AGENTS.md#big-steps-group-work-dont-micro-step)).

| Area | State on `main` |
|---|---|
| Renderer | Thin RHI (render hardware interface), null, Vulkan 1.3 and WebGPU backends, batched 2D (solid, SDF, textured quads, gradients, shadows, masks, GPU path fill and stroke, clip and transform stacks), lavapipe (Mesa software Vulkan) and CPU pixel goldens |
| Runtime | Fixed-step loop, frame pacing, power-aware idle (a static screen makes no presents), dirty rendering and damage rects, async executors, adaptive quality, structured diagnostics, SQLite storage and secret-store spikes |
| UI engine | Scene graph and W3C-style events, stylesheet engine (layers, media, `@supports`, `var()`), native flex/grid/table layout, text stack (FreeType, HarfBuzz, SheenBidi, weight-selected IBM Plex faces), icons, transitions, keyframes and springs, virtualized lists, LiveCapsule, pending UI (`Suspense`, `useResource`, `useTransition`, `useDeferredValue`) |
| Windowing | Win32 and X11 windows and swapchains, device-loss recovery. UIA and AT-SPI bridges exist but are not yet installed in a host. Wayland not yet |
| Compiler | TSX front end, IR, C++ codegen with a generated `Base<Self>` plus a developer class (ADR-040), forms, lists, animated values, resources, `tessera fmt`, an analysis library (symbols, diagnostics, definition, references, hover, completion, rename) |
| Design time | The same engine in Wasm and WebGPU, plus the Studio in `designer/web`: multi-file projects, a canvas preview with input, text editing and animation, a compile worker with a Problems panel, cross-file search and replace, formatting, version-history modules. Several editor wirings are still open (#984, #988, #583) |
| Samples | `click-demo`, `compiler-demo`, `parity-demo`, `gallery` (the component gallery behind the images below) and `showcase` |

The per-item checklist with evidence paths is in [AGENTS.md](AGENTS.md); the history of what landed is in
[`docs/architecture/implementation-log.md`](docs/architecture/implementation-log.md). Terms are defined in the
[glossary](docs/reference/glossary.md).

## What it looks like

Every image below is a committed **golden**: a reference frame rendered by the engine's own renderer
on Mesa lavapipe (a software Vulkan driver, so it is the same pixels on any machine) and compared pixel
for pixel in CI. They are the `gallery` sample in three themes and a right-to-left layout, the icon set, and a
`LiveCapsule`. See [golden tests](docs/specs/golden-tests-v1.md).

| Light | Dark | High contrast |
|---|---|---|
| ![Buttons, light theme](tests/golden/gallery/light_none.png) | ![Buttons, dark theme](tests/golden/gallery/dark_none.png) | ![Buttons, high contrast](tests/golden/gallery/high_contrast_none.png) |

| Right to left | Icons | LiveCapsule |
|---|---|---|
| ![Buttons, right-to-left layout](tests/golden/gallery/rtl.png) | ![Icon component](tests/golden/gallery/icons_light.png) | ![LiveCapsule, expanded](tests/golden/baseline/live_capsule/expanded_notch_dark.png) |

More pages from the same tree: the charts page (BarChart with the shared axis, grid and legend,
plus the LineChart, AreaChart, Sparkline, PieChart and DonutChart surface slots), the overlay page
with a menu open, and the DataGrid page.

| Charts | Overlays | DataGrid |
|---|---|---|
| ![Charts page](tests/golden/gallery/charts_light.png) | ![Overlay page with a menu open](tests/golden/gallery/wavec_menu.png) | ![DataGrid page](tests/golden/gallery/datagrid_light.png) |

The form page (`tests/golden/gallery/form_plan_mid.png`), safe-area variants (fold, keyboard, notch,
gesture bar) and the CPU raster set under `tests/golden/baseline/cpu_wide/` (borders, gradients, shadows,
masks) are in the same tree.

## What V1 will ship

V1 targets **Windows and Linux** (owner decision, 2026-11-13). Scope and acceptance criteria live in the
nine V1 [GitHub milestones](https://github.com/thnak/Tessera/milestones); this is the promise in plain words.

| # | Milestone | What you get |
|---|---|---|
| M1 | Core runtime | Stylesheet engine, layout, text, input, loop and pacing, async, diagnostics, goldens, window and swapchain, OS events. A static dashboard idles with zero presents; goldens are green on Windows and Linux |
| M2 | Compiler and animation | JSX/TSX to native C++ with `useState`, `useEffect`, `useRef` and animated values that keep your hand-written C++ across regeneration; CSS animation and transition events |
| M3 | Backends and shader chain | Versioned RHI, `shader_id` registry, one GLSL source for every backend, a backend conformance suite, support tiers, a guide to writing a backend, and `backdrop-filter` glass ([`glass-v1.md`](docs/specs/glass-v1.md)) |
| M4 | Design-time preview | The same engine in the browser (see Design time below) |
| M5 | Application framework | `Application` and window lifecycle, services (`useService<T>()`), task scopes and timers, `Observable<T>`, native render surfaces, storage, multiple windows, tray apps |
| M5b | Component library | The first bundled components (library stages 0 and 1, see below): controls, inputs, layout, overlays and dialogs, feedback, `Image` and `List`, and the Settings starter template |
| M6 | Data-heavy UI | Zero-allocation chart series, retained/immediate hybrid nodes with damage rects, frame-budget metrics, a streaming dashboard under sustained load |
| M7 | Platform breadth and accessibility | Windows and Linux complete: window, input, IME, lifecycle, full-screen, cursor, translucent windows (Mica, Acrylic, compositor blur); UIA and AT-SPI accessibility |
| M8 | Release readiness | Packaging, updates, crash capture with symbolication, security review, versioning policy for RHI, IR and project config, `i18n`, navigation and networking modules, release CI lanes |

V1 acceptance: a real app ships and passes validation layers and golden tests in CI.

### Bundled component library (`tessera-ui`)

Source plus generated C++ built only on public APIs ([ADR-032](decisions/ADR-032-bundled-component-library.md)).
V1 ships **stage 0** (behavior primitives, the Instrument design tokens with light, dark and high-contrast
themes, bundled fonts, `tessera icons add`) and **stage 1** (core controls, inputs, layout, feedback,
`SafeArea`, `Image`, `List`, `Tooltip`; enough for a settings screen). Every component documents its role,
keyboard and focus behavior, reduced motion and high contrast.

### Not in V1

Specified and kept for later: macOS (native Metal, [ADR-053](decisions/ADR-053-native-metal-backend.md)),
Android, iOS, fold and posture support, and library stages 2 to 6 (element transitions, `LiveCapsule`,
media, map, PDF viewer; see the [documentation map](docs/README.md)).

## Toolkit

What a developer will use, and where each piece stands.

| Tool | Purpose | State |
|---|---|---|
| `tessera_codegen_cli` | TSX to C++ with the generated base class and a developer class | Exists (`src/compiler/codegen`) |
| `tessera` CLI: `new`, `dev`, `build`, `run` | Project templates, a prebuilt toolchain, a five-minute first app ([#77](https://github.com/thnak/Tessera/issues/77)) | Planned for V1; described in [getting started](docs/guides/getting-started.md) |
| `tessera icons add` | Import Iconify icons through a license gate ([#238](https://github.com/thnak/Tessera/issues/238)) | Planned for V1 |
| Theme generator | Instrument token sets from one seed color with enforced WCAG contrast ([#79](https://github.com/thnak/Tessera/issues/79)) | Planned for V1 |
| Headless harness | Deterministic offscreen frames, automation ids, golden diffs for agents ([guide](docs/guides/agent-automation.md)) | Exists |
| `tessera-mcp` | stdio MCP adapter over the harness session ([#172](https://github.com/thnak/Tessera/issues/172)) | Planned for V1 |
| Devtools and hot reload | `#line` mapping to TSX, state-keeping hot reload, in-app error overlay ([#78](https://github.com/thnak/Tessera/issues/78)) | Planned for V1 |
| Public API listings | Committed header and component listings with a CI gate ([#76](https://github.com/thnak/Tessera/issues/76)) | Planned for V1 |
| CPU benchmark | A GPU-free 12,000-node benchmark with a committed budget ([#241](https://github.com/thnak/Tessera/issues/241)) | Planned for V1 |
| Wiki client | Static client for the GitHub Wiki guides (`tools/wiki`; Node is design-time only) | Exists |

## Design time

The designer runs the **real C++ engine** in a browser through Emscripten and WebGPU. It is not an emulator
and not a second renderer ([design](docs/design/designer.md)). What exists today, in `designer/web`:

1. The compiler, analysis and formatter in Wasm, behind a worker services protocol
   ([studio-services](docs/specs/studio-services-v1.md)): diagnostics, symbols, definition, references,
   hover, completion, rename, format, search.
2. An IR evaluator in the browser, so hooks and handlers run without a native build.
3. A WebGPU canvas preview with browser input, text editing, animation and pending-UI resources;
   component state survives edits.
4. A multi-file Studio: project folders, a Problems panel, cross-file search and replace.

Still to come: editor wiring for the analysis features, version-history UI, theme and asset editors, device
skins, and size and latency budgets in CI. Acceptance: the same screen previews in a browser and matches
native output within the golden tolerance. Native hot reload, the in-app error overlay and `tessera-mcp`
complete the loop for agents.

Contributions: see [CONTRIBUTING.md](CONTRIBUTING.md) for setup, build/test, code style, documentation rules, and the PR checklist.

## Documents

Start with the [documentation map](docs/README.md) and [architecture overview](docs/architecture/overview.md).

- [Architecture overview](docs/architecture/overview.md)
- [Module map](docs/architecture/module-map.md)
- [Getting started](docs/guides/getting-started.md)
- [Design plan v1](../ui_framework_design_plan_v1.md) (file in the parent directory of this repository, not tracked here)
- [Execution plan & workload breakdown](../ui_framework_execution_plan.md) (file in the parent directory of this repository, not tracked here)
- Architecture decisions: [`decisions/`](decisions/) — index at
  [`decisions/README.md`](decisions/README.md)
- [Project generator & developer config](docs/guides/project-generator.md)
- [Developer workflow & protected regions](docs/guides/developer-workflow.md)
- [`tessera.json` schema v1](docs/specs/project-config-v1.md)
- [Code style & build cache](docs/guides/code-style.md)
- [Dependency map](docs/specs/dependencies.md)
- [Renderer / RHI design](docs/design/renderer.md), [GPU docs](docs/design/gpu/README.md),
  [anti-aliasing](docs/design/antialiasing.md)
- [Scene graph & events](docs/design/scene-graph.md)
- [UI model](docs/design/ui-model.md)
- [Layout / text / animation](docs/design/layout.md), [text](docs/design/text.md),
  [animation](docs/design/animation.md), [animation runtime](docs/design/animation-runtime/README.md)
- [Responsive / accessibility](docs/design/responsive.md), [accessibility](docs/design/accessibility.md)
- [Stylesheet engine spec](docs/specs/stylesheet-v1.md)
- [Compiler / IR / component model](docs/design/compiler.md), [IR spec](docs/specs/ir-v1.md),
  [component model](docs/specs/component-model-v1.md)
- [UI virtualization](docs/specs/virtualization-v1.md)
- [Design-time viewer](docs/design/designer.md)
- [Runtime config spec](docs/specs/runtime-config-v1.md)
- [Runtime loop & frame pacing](docs/design/game-loop.md)
- [Dirty rendering & invalidation](docs/design/dirty-rendering.md)
- [Performance & power](docs/design/performance.md)
- [Window resize & lifecycle](docs/design/window-resize.md)
- [HAL](docs/design/hal.md), [OS events & foldables](docs/specs/os-events-v1.md)
- [Mobile integration](docs/design/mobile-integration.md)
- [Memory model](docs/specs/memory-model-v1.md), [buffer config & tunables](docs/specs/buffer-config-v1.md),
  [tunables guide](docs/guides/tunables.md), [bridges](docs/design/bridges.md)
- [Startup & loading](docs/design/startup-and-loading.md), [resource lifecycle](docs/specs/resource-lifecycle-v1.md),
  [loading matrix](docs/guides/loading-matrix.md), [error boundaries](docs/specs/error-boundaries-v1.md),
  [deep linking](docs/specs/deep-linking-v1.md), [deep-linking guide](docs/guides/deep-linking.md)
- [Automation IDs](docs/specs/automation-ids-v1.md), [headless automation](docs/specs/headless-automation-v1.md),
  [agent guide](docs/guides/agent-automation.md), [Lighthouse audits](docs/specs/lighthouse-audit-v1.md)
- [Custom native elements](docs/specs/custom-elements-v1.md), [custom elements guide](docs/guides/custom-elements.md)
- [Text editing](docs/specs/text-editing-v1.md), [scroll/gestures](docs/specs/scroll-and-gestures-v1.md),
  [animation/overscroll](docs/specs/animation-v1.md), [view transitions](docs/specs/view-transitions-v1.md), [overlays/layers](docs/specs/overlays-and-layers-v1.md),
  [forms/validation](docs/specs/forms-and-validation-v1.md)
- [Navigation](docs/specs/navigation-v1.md), [state restoration](docs/specs/state-restoration-v1.md),
  [platform shell](docs/specs/platform-shell-v1.md), [i18n](docs/specs/i18n-v1.md),
  [accessibility](docs/specs/accessibility-v1.md), [async data](docs/specs/async-data-v1.md)
- [Devtools](docs/specs/devtools-protocol-v1.md), [updates/distribution](docs/specs/updates-and-distribution-v1.md),
  [crash reporting](docs/specs/crash-reporting-v1.md), [component library](docs/design/component-library.md),
  [sample apps](docs/guides/sample-apps.md), [media/export](docs/design/media-and-export.md)
- [App-completeness cross-check](docs/architecture/app-completeness-cross-check-v1.md) —
  ownership, conflicts, gap register, consolidated open questions
- [Gap resolutions](docs/architecture/app-completeness-gap-resolutions-v1.md) —
  resolved/deferred decisions ([ADR-033](decisions/ADR-033-app-completeness-gap-resolutions.md))
- [Async runtime](docs/design/async.md)
- [Threading & memory](docs/design/threading-and-memory.md)
- [Resources](docs/design/resources.md), [services](docs/design/services/README.md),
  [security](docs/design/security.md)
- [Diagnostics & profiling](docs/design/diagnostics.md)
- [Diagnostics config](docs/specs/diagnostics-config-v1.md)
- [Input handler](docs/design/input.md)
- [Testing](docs/guides/testing.md), [golden tests](docs/specs/golden-tests-v1.md)
- [Packaging](docs/guides/packaging.md), [build & packaging design](docs/design/build-and-packaging.md)
- [Debugging](docs/guides/debugging.md), [glossary](docs/reference/glossary.md)
- [Batched2D reference image](docs/images/batched2d.png)
- Design / specs / guides: [`docs/`](docs/)

## Repository layout

```text
Tessera/
├── docs/                 design notes, specs, RFCs, guides, research
├── decisions/            ADRs (ADR-001 ...)
├── include/tessera/      public headers
├── src/
│   ├── core/             object, memory, threading, event, resource
│   ├── hal/              window, display, input, graphics, audio,
│   │                     filesystem, power, timer, lifecycle
│   ├── ui/               view, scene, layout, style, animation, responsive,
│   │                     text, accessibility
│   ├── rendering/        rhi, gpu, scenegraph, scheduler, resources, null,
│   │                     backend/{vulkan,webgpu}, software
│   ├── services/         i18n, navigation, notification, storage, networking
│   ├── diagnostics/      logging, profiling, crash
│   ├── compiler/         analyzer, rules, ir, codegen, merger
│   ├── platform/         windows, linux (macos, android: post-V1)
│   └── runtime/          C++ support runtime for generated code
├── designer/             web (Wasm viewer) + native (IPC host)
├── tests/                unit, integration, golden, fixtures, benchmarks
├── samples/              click-demo, compiler-demo, parity-demo, gallery, showcase
├── tools/                shaders, font, build tooling
├── third_party/          vendored dependencies
├── cmake/                CMake helpers
├── scripts/              dev / CI scripts
└── .github/              CI workflows, issue templates
```

## Build

Requirements: CMake >= 3.24, a C++23 compiler, and the Vulkan SDK
(`VULKAN_SDK` set; `glslc`, the GLSL-to-SPIR-V shader compiler, in the SDK `Bin/` or on `PATH`).

Windows (MSVC 2022/2026):

```powershell
cmake --preset vs2026
cmake --build --preset vs2026-release
ctest --preset vs2026-release
.\build\vs2026\tools\poc\vulkan_offscreen\Release\vulkan_offscreen_poc.exe --out offscreen.png
.\build\vs2026\tools\poc\batched2d\Release\batched2d_poc.exe --backend vulkan --out batched2d.png
```

Manual fallback: `cmake -S . -B build -G "Visual Studio 18 2026" -A x64` (or
`"Visual Studio 17 2022"`), then build/ctest as before.

Linux (headless, Mesa lavapipe, a software Vulkan driver):

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
  ./build/dev/tools/poc/vulkan_offscreen/vulkan_offscreen_poc --out offscreen.png
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
  ./build/dev/tools/poc/batched2d/batched2d_poc --backend vulkan --out batched2d.png
```

Tools and demos:

- `vulkan_offscreen_poc` — Vulkan 1.3 dynamic rendering into an offscreen image, read back to
  host memory, written as a PNG (no window, no swapchain).
- `batched2d_poc` — RHI + batched 2D: solid/SDF/textured quads, clip and transform stacks,
  PNG + raw RGBA output. `--backend null` runs without a GPU.
- `merger_poc` — injects developer protected regions (hand-written C++ blocks that survive regeneration) into freshly generated C++.

## Tooling

- `.clang-format`, `.clang-tidy`, `.editorconfig`
- `CMakePresets.json`: `dev`, `release`, `ci`, `vs2026`, `vs2022`
- `scripts/format.ps1` / `scripts/format.sh` (with `--check`)
- `scripts/lint.ps1` / `scripts/lint.sh`
- Compiler cache: `TESSERA_USE_COMPILER_CACHE=ON` (prefers `sccache`, supports `ccache`)
- Linux: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev`
- Windows: `cmake --preset vs2026 && cmake --build --preset vs2026-release`

## Renderer detail

![Voyage rendered by the engine on lavapipe](https://raw.githubusercontent.com/thnak/TesseraMvp/main/tessera/docs/images/journey.png)

- Thin RHI + null backend (records commands, no GPU) + Vulkan 1.3 backend using **volk** (Vulkan loader library) and **VMA** (Vulkan Memory Allocator).
- Batched 2D: solid quads, SDF (signed distance field) rounded rects, textured quads, scissor clip stack, affine
  transform stack.
- Scene graph with hit testing and W3C-style capture/target/bubble events.
- Offscreen demo writes a deterministic PNG and raw RGBA; CI runs a Vulkan smoke test (a short render with no pixel comparison).
- Big Step B2 runtime foundations: full-CSS stylesheet engine, native layout contexts, text-measurement stub,
  input normalization/dispatch, fixed-step loop, dirty rendering/damage, FPS cap/vsync/VRR, frame
  pacing, diagnostics, and the animation runtime (transitions, keyframes, springs,
  pause/fills/stop/restart, reduced motion, loop bridge).
- Defaults are **power-aware**: static UI idles (no presents/GPU work), no busy-wait, no
  full-GPU target; continuous/benchmark modes are explicit.
- Big Step B2/B3 design: async/await runtime (no UI blocking), resize/DPI/lifecycle with OS compliance,
  normalized OS events across desktop/mobile/foldables, structured diagnostics/tracing/profiling.
- Big Step B2 next: real text stack (font loading, shaping, glyph atlas), lavapipe pixel goldens,
  HAL clock/wait integration, and a damage-aware batched redraw path.

## Next

Open work is tracked as GitHub issues grouped by the eight V1 milestones, and in the checklist in
[AGENTS.md](AGENTS.md). Decisions are in [`decisions/`](decisions/README.md) (ADR-001 to ADR-078).

## License

MIT. See [LICENSE](LICENSE).

Third-party components and their licenses are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The canonical dependency map is
[docs/specs/dependencies.md](docs/specs/dependencies.md).
