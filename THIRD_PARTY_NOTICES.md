# Third-party notices

Tessera is licensed under the MIT License (see [`LICENSE`](LICENSE)).

This file lists third-party components and their licenses. The canonical dependency map with
modules, roles, and status is [`docs/specs/dependencies.md`](docs/specs/dependencies.md).

> This is the Phase 0/B1 set plus the planned V1 dependency set. It will be replaced by a
> generated file based on the resolved dependency graph. Do not remove copyright or license
> text from vendored code.

## In this repository (Phase 0)

### stb_image_write

- Files: `third_party/stb/stb_image_write.h`
- License: Public domain / MIT (dual)
- Copyright: Sean Barrett and contributors
- Upstream: https://github.com/nothings/stb

### stb_image

- Files: `third_party/stb/stb_image.h`
- License: Public domain / MIT (dual)
- Copyright: Sean Barrett and contributors
- Upstream: https://github.com/nothings/stb

### Monocypher

- Used by: `src/appfw/update/` (Ed25519 signatures of update manifests)
- Fetched at configure time from
  `https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz` (SHA-256
  `bc1ca30b1b2654e4e7daf2492c0d204200e55137f23fda6b7142fd7d523bd6b4`); not vendored in the tree
- License: BSD-2-Clause (upstream also offers CC0-1.0)
- Copyright: Copyright (c) 2017-2023 Loup Vaillant, 2017-2019 Michael Savage, 2017-2023 Fabio Scotoni
- Upstream: https://monocypher.org

### cgltf

- Files: `third_party/cgltf/cgltf.h`
- Used by: `src/ui/viewer3d/` (glTF 2.0 parsing for the 3D viewer, ADR-099 slice 1)
- License: MIT
- Copyright: Copyright (c) 2018-2021 Johannes Kuhlmann
- Upstream: https://github.com/jkuhlmann/cgltf (v1.15, commit `360db1a95480fe102ae9c69b27c5d101167ff5ba`, SHA-256 `e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec`)

### QR Code generator library

- Version 1.8.0, fetched at configure time (SHA-256 2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60), statically linked
- License: MIT
- Copyright: Project Nayuki
- Upstream: https://github.com/nayuki/QR-Code-generator

### libjpeg-turbo

- Used by: `src/rendering/image/` (scaled JPEG decode, issue #14)
- Fetched at configure time from
  `https://github.com/libjpeg-turbo/libjpeg-turbo/archive/refs/tags/3.0.4.tar.gz` (pinned SHA-256);
  not vendored in the tree. Built as plain C without SIMD, TurboJPEG or tools
- License: BSD-3-Clause / IJG (the zlib-licensed SIMD code is not built)
- Copyright: libjpeg-turbo contributors, Independent JPEG Group
- Upstream: https://github.com/libjpeg-turbo/libjpeg-turbo (3.0.4)

### libwebp

- Used by: `src/rendering/image/` (WebP decode, issue #14)
- Fetched at configure time from
  `https://github.com/webmproject/libwebp/archive/refs/tags/v1.4.0.tar.gz` (pinned SHA-256);
  not vendored in the tree. Only libwebp, libwebpdemux and sharpyuv are built
- License: BSD-3-Clause
- Copyright: Google LLC
- Upstream: https://github.com/webmproject/libwebp (1.4.0)

### Vulkan SDK components (Vulkan-Headers, Vulkan-Loader, Vulkan-ValidationLayers, shaderc/glslc)

- Used by: `src/rendering/backend/vulkan/`, build step
- License: Apache-2.0
- Copyright: The Khronos Group Inc. and contributors
- Upstream: https://github.com/KhronosGroup/Vulkan-Headers,
  https://github.com/KhronosGroup/Vulkan-Loader,
  https://github.com/KhronosGroup/Vulkan-ValidationLayers,
  https://github.com/google/shaderc

### Vulkan Memory Allocator (VMA)

- Files: `third_party/vma/vk_mem_alloc.h`
- Used by: `src/rendering/backend/vulkan/`
- License: MIT
- Copyright: Advanced Micro Devices, Inc. and contributors
- Upstream: https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator

### volk

- Files: `third_party/volk/volk.h`, `third_party/volk/volk.c`
- Used by: `src/rendering/backend/vulkan/`
- License: MIT
- Copyright: Arseny Kapoulkine and contributors
- Upstream: https://github.com/zeux/volk

### FreeType

- Used by: `src/ui/text/`
- Fetched at configure time from
  `https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.tar.gz` (pinned SHA-256);
  not vendored in the tree
- License: FreeType License (FTL, BSD-style); the GPL option is not used
- Copyright: The FreeType Project and contributors
- Upstream: https://github.com/freetype/freetype (2.13.3)

### HarfBuzz

- Used by: `src/ui/text/`
- Fetched at configure time from
  `https://github.com/harfbuzz/harfbuzz/archive/refs/tags/10.2.0.tar.gz` (pinned SHA-256);
  not vendored in the tree
- License: MIT
- Copyright: HarfBuzz contributors
- Upstream: https://github.com/harfbuzz/harfbuzz (10.2.0)

### ThorVG

- Used by: `src/rendering/path/` (PathRasterizer implementation)
- Fetched at configure time from
  `https://github.com/thorvg/thorvg/archive/refs/tags/v1.1.3.tar.gz` (pinned SHA-256);
  not vendored in the tree
- License: MIT
- Copyright: 2020 - 2026 ThorVG Project
- Upstream: https://github.com/thorvg/thorvg (v1.1.3)

### RapidJSON (inside ThorVG)

- Used by: ThorVG's Lottie loader and `src/rendering/path/lottie_graph.cpp`, linked only into an
  application that uses `<Lottie>`
- From the pinned ThorVG archive (`src/loaders/lottie/rapidjson`); not vendored in the tree
- License: MIT
- Copyright: 2015 THL A29 Limited, a Tencent company, and Milo Yip
- Upstream: https://github.com/Tencent/rapidjson

### IBM Plex Sans and IBM Plex Mono (opt-in font pack)

- Files: `packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-{Regular,SemiBold,Bold}.ttf`,
  `packages/tessera-fonts/ibm-plex/fonts/IBMPlexMono-{Regular,Bold}.ttf`,
  `packages/tessera-fonts/ibm-plex/OFL.txt`; the manifest `font-pack.json` pins each file by SHA-256
- Used by: apps that opt into the bundled font pack (issue #280); the gallery token swatch goldens. They
  are app assets, never linked into `tessera-ui` or the engine, and an app that does not opt in ships none
- License: SIL Open Font License 1.1 (OFL-1.1), with Reserved Font Name "Plex". The license text is kept
  beside the fonts; the files are unmodified upstream TTFs (no renamed or modified family), and they are not
  sold on their own
- Copyright: Copyright (c) 2017 IBM Corp. All rights reserved.
- Upstream: https://github.com/IBM/plex (`packages/plex-sans`, `packages/plex-mono`, `fonts/complete/ttf`,
  fetched 2026-11-28)

### IBM Plex Sans (preview font)

- Files: `designer/web/public/fonts/IBMPlexSans-Latin.ttf`, `designer/web/public/fonts/OFL.txt`
- Used by: the studio's Canvas preview (`designer/web/`, issue #387), which paints `Text` and `Button`
  content with it. The page fetches the file from its own origin and passes the bytes to the preview
  module, so the face ships as a **page asset** and not inside the Wasm module or any native binary.
- License: SIL Open Font License 1.1 (OFL-1.1), with Reserved Font Name "Plex"
- Copyright: Copyright (c) 2017 IBM Corp. All rights reserved.
- Upstream: https://github.com/IBM/plex
- The shipped file is a subset of `IBMPlexSans-Regular.ttf` (Latin-1 plus the punctuation a preview
  sample uses; 372 glyphs, 38400 bytes raw / 19534 gzip), produced with `fontTools.subset` and the
  `kern, liga, clig, ccmp, mark, mkmk, locl, calt` layout features. Subsetting does not change the
  license: the OFL text travels beside the file, the family's Reserved Font Name is not used as the
  name of a *modified* family, and the subset is not sold on its own. Issue #280 (the bundled font
  pack) is the slice that will supersede this single preview-only subset.

### Noto Sans (test font)

- Files: `tests/fixtures/fonts/NotoSans-Regular.ttf`, `tests/fixtures/fonts/NotoSansHebrew-Regular.ttf`, `tests/fixtures/fonts/OFL.txt`
- Used by: deterministic unit and golden tests
- License: SIL Open Font License 1.1 (OFL-1.1)
- Copyright: The Noto Project Authors
- Upstream: https://github.com/notofonts/noto-fonts

### Phudu (test font)

- Files: `tests/fixtures/fonts/Phudu-ExtraBold.ttf`, `tests/fixtures/fonts/OFL-Phudu.txt`
- Used by: `font_family` and `font_family_golden` tests
- License: SIL Open Font License 1.1 (OFL-1.1)
- Copyright: Copyright 2022 The Phudu Project Authors
- Upstream: https://github.com/duongtrtype/DTPhudu

### Twemoji Mozilla (emoji font)

- Files: `tests/fixtures/fonts/Twemoji.Mozilla.ttf` (v0.7.0, COLRv0), `tests/fixtures/fonts/TWEMOJI-LICENSE.txt`
- Used by: `emoji_font` test; the intended emoji face at the end of a font stack
- License: CC-BY 4.0 (graphics, Twitter, Inc and other contributors); MIT (font build, Mozilla)
- Attribution: "Twemoji" graphics copyright Twitter, Inc and other contributors, licensed under CC-BY 4.0; COLRv0 build by Mozilla
- Upstream: https://github.com/mozilla/twemoji-colr

### Mesa (lavapipe)

- Used by: CI only; not shipped in an application
- License: MIT
- Copyright: Mesa contributors
- Upstream: https://gitlab.freedesktop.org/mesa/mesa

### libX11 (system library)

- Used by: `src/platform/linux/` (X11 window), `src/rendering/backend/vulkan/` (Xlib surface)
- License: MIT/X11
- Copyright: X.Org Foundation and contributors
- Upstream: https://gitlab.freedesktop.org/xorg/lib/libx11
- Linked dynamically from the operating system when X11 is found at configure time; not
  vendored or redistributed with Tessera.

### libxkbcommon (system library)

- Used by: `src/platform/linux/window_wayland_xkb.cpp` (Wayland keyboard keymap, text, Compose)
- License: MIT (X11-style, per upstream COPYING)
- Copyright: Daniel Stone, Ran Benita, Red Hat and other contributors
- Upstream: https://github.com/xkbcommon/libxkbcommon
- Linked dynamically from the operating system when found at configure time (Wayland builds
  only); not vendored or redistributed with Tessera.

### GStreamer and GLib (user-installed, not linked)

- Used by: `src/platform/linux/media/` (the Linux media provider)
- License: LGPL-2.1-or-later
- Copyright: the GStreamer and GLib contributors
- Upstream: https://gstreamer.freedesktop.org, https://gitlab.gnome.org/GNOME/glib
- Loaded with `dlopen` from the user's system when a media source is opened; never linked,
  vendored or redistributed with Tessera. Only their headers are read at build time.

## Planned V1 dependencies

| Component | License | Copyright / upstream |
|---|---|---|
| SPIRV-Reflect | Apache-2.0 | Google / Khronos |
| Perfetto SDK | Apache-2.0 | Google |
| AndroidX WindowManager | Apache-2.0 | Google / Android Open Source Project |
| FreeType | FreeType License (BSD-style) | The FreeType Project |
| HarfBuzz | MIT | HarfBuzz contributors |
| SheenBidi | Apache-2.0 | Tejus Adiga |
| ICU | Unicode License v3 | Unicode, Inc. / ICU contributors |
| ThorVG | MIT | ThorVG Project |
| RapidJSON (in ThorVG's Lottie loader) | MIT | THL A29 Limited, a Tencent company, and Milo Yip |
| Skia (fallback) | BSD-3-Clause | Google LLC |
| Dawn | BSD-3-Clause | Google LLC |
| Emscripten | MIT / UIUC | Emscripten contributors |
| emdawnwebgpu (Emscripten port, `v20260423.175430`) | MIT / UIUC (JS bindings), BSD-3-Clause (Dawn headers) | Emscripten contributors; The Dawn & Tint Authors; linked into the Wasm WebGPU build only |
| esbuild-wasm | MIT | Evan Wallace and contributors; lazily loaded in the hosted studio page only for projects with `*.mock.ts` files |
| CodeMirror 6 (`@codemirror/*`), Lezer (`@lezer/*`), `crelt`, `style-mod`, `w3c-keyname` | MIT | Marijn Haverbeke and contributors; bundled in the hosted studio page |
| fflate | MIT | Arjun Barrett; hosted studio zip import/export |
| flexlayout-react | MIT | Copyright (c) 2017 Caplin Systems Ltd; bundled in the hosted studio page (dock layout) |
| React, ReactDOM | MIT | Meta Platforms, Inc. and React contributors; bundled in the hosted studio page and the wiki client, never linked into an app binary or the Wasm engine ([ADR-054](decisions/ADR-054-studio-front-end-react-vite.md), [ADR-024](decisions/ADR-024-native-first-boundaries.md)) |
| react-markdown, rehype-slug, remark-gfm | MIT | their respective authors; bundled in the wiki client (`tools/wiki`) |
| Catch2 | Boost Software License 1.0 | Catch2 contributors |
| Google Benchmark | Apache-2.0 | Google LLC |
| libpng | libpng License | PNG Reference Library authors |
| libjpeg-turbo | BSD-3-Clause / IJG | libjpeg-turbo contributors |
| libwebp | BSD-3-Clause | Google LLC |
| zlib | zlib License | Jean-loup Gailly and Mark Adler |
| libcurl | curl License | Daniel Stenberg and contributors |
| IXWebSocket | BSD-3-Clause | Machine Zone, Inc. |
| mbedTLS | Apache-2.0 | ARM Limited |
| OpenSSL | Apache-2.0 | The OpenSSL Project |
| libsodium | ISC | Frank Denis and contributors |
| sqlite3 (3.54.1, opt-in module) | Public domain | SQLite authors |
| zstd | BSD-3-Clause | Meta Platforms, Inc. |
| spdlog | MIT | Gabi Melman and contributors |
| Tracy | BSD-3-Clause | Bartosz Taudul |
| Crashpad | Apache-2.0 | Google LLC |
| {fmt} | MIT | Victor Zverovich |
| glm | MIT | G-Truc Creation |
| mimalloc | MIT | Microsoft Corporation |
| nlohmann-json / Inja | MIT | their respective authors |
| simdjson | Apache-2.0 | their respective authors |
| libFuzzer | Apache-2.0 with LLVM exception | LLVM Project |
| Noto Sans / Inter | SIL Open Font License 1.1 | their respective authors |
| Twemoji Mozilla | CC-BY 4.0 (graphics), MIT (build) | Twitter, Inc and contributors; Mozilla |
| libunibreak | zlib | Wu Yongwei and libunibreak contributors |
| lunasvg | MIT | lunasvg contributors |
| miniaudio | Public domain / MIT-0 | David Reid (mackron) |
| Breakpad | BSD-3-Clause | Google LLC / Breakpad authors |
| rpmalloc | MIT / Public domain | Mattias Jansson |

## Build-time tools (not linked or shipped)

| Tool | License | Notes |
|---|---|---|
| clang-format / clang-tidy | Apache-2.0 with LLVM exception | formatting and linting |
| CMake | BSD-3-Clause | build system |
| Ninja | Apache-2.0 | build tool |
| sccache | Apache-2.0 | optional compiler cache (preferred) |
| ccache | GPL-3.0-or-later | optional compiler cache; separate program, not linked |
| Node.js | MIT | build scripts for the hosted studio and the `tools/wiki` client, and the `tessera-mcp` stdio server; design-time tooling, never linked into the app |
| Vite, @vitejs/plugin-react | MIT | static build of the studio page and the wiki client ([ADR-054](decisions/ADR-054-studio-front-end-react-vite.md)); the toolchain is never shipped |
| TypeScript, @types/react, @types/react-dom | Apache-2.0 / MIT | TSX type checking and React type declarations for both front ends; never shipped |
| esbuild 0.28.2 (Vite's transformer and minifier) | MIT | Go binary invoked by Vite at build time only; never shipped, never linked into the app or the Wasm engine |
| Rollup 4.x (Vite's bundler) | MIT | JavaScript bundler Vite calls at build time only; the bundles it emits ship, the tool does not |
| SPIRV-Cross, SPIRV-Tools (spirv-val, spirv-opt) | Apache-2.0 | from the pinned Vulkan SDK; only with `TESSERA_SHADER_CROSS=ON` (ADR-049); output stays in the build directory |
| DirectX Shader Compiler (dxc) | University of Illinois/NCSA | from the pinned Vulkan SDK; only validates generated HLSL under `TESSERA_SHADER_CROSS=ON` |
| naga-cli 30.0.1 | MIT OR Apache-2.0 | `cargo install naga-cli --version 30.0.1 --locked` (pin in `tools/naga-version.txt`); `TESSERA_SHADER_CROSS=ON` and the WebGPU CI lane; SPIR-V to WGSL and WGSL validation |
| emsdk 7.0.0 (Emscripten SDK manager, bundled Node.js and Python) | MIT | installs the pinned Emscripten (`tools/emsdk-version.txt`) outside the repository for the `wasm-webgpu` preset and the WebGPU CI lane |
| Playwright + headless Chromium | Apache-2.0 / BSD-style | **build-and-test tooling, never shipped**: `scripts/ci/preview_browser_*.mjs` drive the assembled studio page in a real browser (device handover, live edit, pointer input, project IO, the workbench). Declared in `scripts/ci/package.json` with a committed lockfile, never in `designer/web/package.json`. `preview_browser_canvas_handover.mjs` runs in the Pages CI lane; the rest are developer-run. |

## Design references (not linked, no code copied)

These are read at design time only. No source, documentation prose, examples, palettes or assets
are copied, and no package is a dependency. See
[`docs/specs/dependencies.md`](docs/specs/dependencies.md) (Not dependencies, deliberate).

- **Astryx** — Copyright (c) 2026 Meta Platforms, Inc. and affiliates. MIT License.
  Upstream: <https://github.com/meta/astryx> (reviewed commit
  `2c21084c7fac805a428b0bf928582505146bc43b`). Reference for the component catalogue and anatomy
  ([ADR-064](decisions/ADR-064-astryx-style-component-system.md),
  [`docs/design/component-catalogue/`](docs/design/component-catalogue/README.md)).
- **ApexCharts** — Copyright (c) ApexCharts contributors. Dual-licensed (commercial above a
  revenue threshold). Upstream: <https://github.com/apexcharts/apexcharts.js> (reviewed commit
  `10db4c7176b2b08116c4bd71c97013f430710062`). Only the public options API names and shapes are
  used, re-typed in Tessera's own records
  ([`docs/reference/chart-options-typed.md`](docs/reference/chart-options-typed.md)).

## Not linked

- **AT-SPI / libatspi / glib** (LGPL-2.1): not linked, because static linking is a
  requirement (ADR-012); GLib is only loaded at run time, with GStreamer (above). Linux accessibility is expected to use the D-Bus protocol or an
  optional runtime-only integration.
- **libdbus** (AFL-2.1 / GPL-2.0+): not linked.
- **GPL/AGPL components**: not allowed in the shipped core.

## Icon sets (imported at build time, not linked)

Iconify sets are content, not a linked dependency: `tessera icons add` reads a **pinned on-disk copy**
of a set, and only the icons an app references are converted and embedded. Assets are never fetched
from the Iconify API at run time, and the tool never opens a network connection
(ADR-047 item 8, [`docs/design/component-library.md`](docs/design/component-library.md)).

The checked-in pin (`tests/fixtures/icons/`, exact files, versions and SHA-256 values in
`tests/fixtures/icons/PIN.txt`) is:

| Set | Package | Version | License | Copyright | Tarball SHA-256 |
|---|---|---|---|---|---|
| `tabler` | `@iconify-json/tabler` | 1.2.52 | MIT | Paweł Kuna / Tabler Icons | `4b69cf6f0e7a579c65cf6cbc3860bbb7eb78404ebf9cb34d35bd11b51b9f7ba2` |
| `mdi` | `@iconify-json/mdi` | 1.2.3 | Apache-2.0 | Pictogrammers | `ddd817a7213f91de51147943915c0cda8c8b818a53c92b5c068cfa9883c6d7ac` |
| `streamline-cyber-color` | `@iconify-json/streamline-cyber-color` | 1.2.2 | CC-BY-4.0 | Streamline | `bc71bb624b8a500841e2e47c0175bf13dfb99b38a6ddc2421d3ac21331e21eac` |

The CC-BY-4.0 set requires attribution, written by the importer into the generated
`ICON_LICENSES.txt` (for the library set, `packages/tessera-ui/icons/ICON_LICENSES.txt`; for the
end-to-end golden, `tests/golden/icons/basic/ICON_LICENSES.txt`). The synthetic `bsd3`, `gpl3`,
`mpl`, `nc`, `sharealike` and `unknown` directories under `tests/fixtures/icons/` are metadata-only
license-gate fixtures, not shipped content.

- Accepted licenses: MIT, ISC, Apache-2.0, BSD-2-Clause/BSD-3-Clause/0BSD, CC0-1.0, OFL-1.1.
- CC-BY sets are accepted and add an attribution block to the generated `ICON_LICENSES.txt`.
- Share-alike sets (CC-BY-SA) are accepted only with an explicit `--allow-share-alike`.
- GPL-family, non-commercial, weak-copyleft and unknown licenses are rejected, and the message names
  the set, the license as recorded and the reason (`tools/icons/src/icon_license.cpp`).
- The generated attribution for an import is `ICON_LICENSES.txt` next to the generated
  `icons.manifest` and `icons.g.hpp`. The repository's own end-to-end example, generated from the
  pinned fixture sets, is checked in at `tests/golden/icons/basic/ICON_LICENSES.txt`.

## Updating this file

1. Add the dependency to `docs/specs/dependencies.md` first.
2. Record the license and copyright holder here.
3. In Big Step B, replace this hand-written file with a generator that reads the resolved
   dependency graph (vcpkg/CMake) and emits the notices automatically.
