# Consuming Tessera from another project

Status: implemented (issue #1846). Four supported ways to consume the framework; the local proof is
[`scripts/check_consume.py`](../../scripts/check_consume.py) and CI runs all four on Linux and
Windows in [`.github/workflows/consume.yml`](../../.github/workflows/consume.yml). Static linking
([ADR-012](../../decisions/ADR-012-static-linking.md)) and the license/notice bundle
([`packaging.md`](packaging.md)) are part of every package.

## Overview

| Route | Needs an install? | How the framework is found |
|---|---|---|
| CMake package (`find_package(Tessera CONFIG COMPONENTS ...)`) | yes (`cmake --install`) | `CMAKE_PREFIX_PATH=<prefix>` |
| FetchContent / `add_subdirectory` | no | the checkout |
| vcpkg overlay port (`ports/tessera`) | no (vcpkg builds it) | vcpkg toolchain |
| Conan recipe (`conanfile.py`) | no (Conan builds it) | Conan toolchain + package prefix |

All four use the same application helpers: `tessera_add_app()` builds an app from TSX and developer
C++ and runs the TSX compiler as a build step; `tessera_add_component_library()` builds a reusable
component library the same way. Neither needs a hand-kept list of generated files.

## 1. CMake package

A top-level configure/install (or `-DTESSERA_INSTALL=ON` when Tessera is a subproject) writes a
relocatable prefix:

```text
include/tessera/...                  public headers, merged from every include root
lib/libtessera_*.a (or .lib)         framework static libraries
lib/tessera_deps/...                 static third-party archives referenced by the link graph
lib/cmake/Tessera/                   TesseraConfig.cmake, TesseraTargets.cmake, TesseraDeps.cmake,
                                     TesseraConfigVersion.cmake, TesseraApp.cmake,
                                     tessera_app_variant.cmake
bin/tessera_codegen[.exe]            TSX -> C++ compiler (build-host tool)
bin/tessera_identity[.exe]           app identity generator (build-host tool)
share/tessera/packages/tessera-ui    bundled component library (staged into apps)
share/tessera/packages/tessera-fonts bundled font pack
share/tessera/licenses/              LICENSE, THIRD_PARTY_NOTICES.md, THIRD_PARTY_LICENSES.txt, sbom.spdx.json
share/tessera/tessera-variant.json   build variant manifest
```

```bash
# Build and install an SDK for the host (GPU-free minimal example options; defaults work too)
cmake -S . -B build/sdk -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DTESSERA_BUILD_TESTS=OFF -DTESSERA_BUILD_POC=OFF -DTESSERA_BUILD_TOOLS=OFF \
  -DTESSERA_BUILD_GALLERY=OFF -DTESSERA_BUILD_VULKAN=OFF -DTESSERA_ENABLE_THORVG=OFF
cmake --build build/sdk
cmake --install build/sdk --prefix /opt/tessera
```

An external project finds the package and requests the components it links:

```cmake
cmake_minimum_required(VERSION 3.24)
project(my_app LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # Windows static CRT

find_package(Tessera CONFIG REQUIRED COMPONENTS element scene style)

tessera_add_app(my_app
    ENTRY ui/App.tsx
    NAMESPACE my_app
    SOURCES src/main.cpp src/App.cpp
    LIBRARIES Tessera::element Tessera::scene Tessera::style)
```

Configure with `-DCMAKE_PREFIX_PATH=/opt/tessera`. Every exported library is a component named after
its target without the `tessera_` prefix (`app`, `app_window`, `scene`, `style`, `layout`,
`appfw_core`, `harness_image`, ...); `Tessera::<name>` is the imported target. Component names may
also be written `Tessera::app` or `tessera_app`. `find_package(Tessera CONFIG REQUIRED COMPONENTS a b)`
sets `Tessera_<name>_FOUND` and fails a `REQUIRED` request that names a target the package does not
carry (for example `app_window` in a build configured with `TESSERA_BUILD_VULKAN=OFF`).

Third-party archives are exported in the same prefix, so the static link graph is self-contained:
the FetchContent dependencies are `Tessera::dep_<name>` (FreeType, HarfBuzz, SheenBidi, WebP and
sharpyuv), and the vendored libraries carry Tessera target names (`Tessera::jpeg`, `Tessera::old engine`,
`Tessera::stb`, plus `Tessera::cgltf`/`Tessera::thorvg` when those options are enabled). The build
finds Threads, Vulkan, X11 and libcurl through `find_dependency` when the package was built with them.

The installed package also carries the license/notices/SBOM files and the variant manifest from
[`packaging.md`](packaging.md); `tessera_codegen` and `tessera_identity` live in `bin/` and are
never linked into the app.

## 2. FetchContent / add_subdirectory

No install is needed. When Tessera is not the top-level project, repository-only defaults change
while framework defaults stay the same:

| Option | Top-level default | Subproject default |
|---|---|---|
| `TESSERA_BUILD_TESTS` | ON | OFF |
| `TESSERA_BUILD_POC` | ON | OFF |
| `TESSERA_BUILD_TOOLS` | ON | OFF |
| `TESSERA_BUILD_GALLERY` | ON | OFF |
| `TESSERA_INSTALL` | ON | OFF |

`tessera_codegen` and `tessera_identity` are build-host tools and stay available in the build
tree, so `tessera_add_app()` works without installing. The framework
CMake still uses only `PROJECT_SOURCE_DIR`/`PROJECT_BINARY_DIR` for its own paths
(`scripts/check_cmake_embeddable.py` enforces it), and the parent must choose the same static MSVC
runtime before adding the framework, which configure checks.

```cmake
include(FetchContent)
FetchContent_Declare(Tessera
    SOURCE_DIR /path/to/Tessera
    # or GIT_REPOSITORY https://github.com/thnak/Tessera.git GIT_TAG <40-hex-sha>
)
FetchContent_MakeAvailable(Tessera)

tessera_add_app(my_app
    ENTRY ui/App.tsx
    NAMESPACE my_app
    SOURCES src/main.cpp src/App.cpp)
```

`Tessera::<name>` targets resolve in this mode too (imported interface targets over the real build
targets), and `tessera_add_component_library()` creates a static library from a package or app
sub-tree of TSX:

```cmake
tessera_add_component_library(my_widgets
    TSX packages/tessera-ui/Button.tsx packages/tessera-ui/TextField.tsx
    NAMESPACE my_widgets
    SOURCES src/MyWidgets.cpp
    LIBRARIES Tessera::scene Tessera::style Tessera::behavior Tessera::layout)
```

## 3. `tessera_add_app()` and the generated amalgamation

`tessera_add_app(<target> ...)` and `tessera_add_component_library(<target> ...)` live in
`cmake/TesseraApp.cmake` and are installed with the package. Arguments:

| Argument | Meaning |
|---|---|
| `ENTRY <file>` / `TSX <files...>` | TSX entry/entries for `tessera_codegen` (default `ui/App.tsx`) |
| `SOURCES <files...>` | developer C++ (main, developer classes) compiled into the target |
| `NAMESPACE <ns>` | generated C++ namespace (default: sanitized target name) |
| `ROOT <dir>` | project root for `tessera_codegen`/`tessera.json` (default current source dir) |
| `DEV_DIR <dir>` | developer-class directory for scaffolding/checks (default `<root>/src`) |
| `GENERATED_DIR <dir>` | build-tree output directory (default `${CMAKE_CURRENT_BINARY_DIR}/generated`) |
| `PACKAGES_DIR <dir>` | bundled packages root (default: installed/checkout `packages`) |
| `STYLESHEETS <files or globs...>` | sheets the app's C++ attaches, relative to `ROOT`, in attach order; compiled into the style tables after the imported sheets (see below) |
| `VARIANT_MANIFEST <file>` | app variant manifest path (default `${CMAKE_CURRENT_BINARY_DIR}/tessera-variant.json`) |
| `LIBRARIES <targets...>` | link libraries (app default: `Tessera::app_window` when present, else `Tessera::app`, plus `Tessera::harness_image` and `Tessera::element_scene`) |

The build step runs `tessera_codegen --write --out <gen> --root <root> --dev-dir <dev>
--amalgamate <gen>/<ident>_generated.cpp --used-hooks <gen>/<ident>_used_hooks.txt`. `--amalgamate`
(issue #1846) writes one fixed-name C++ translation unit that `#include`s every generated and
scaffolded `.cpp` of the import graph, so CMake adds exactly one source path to the target at
configure time and the compiler discovers generated headers and sources at build time.
`--used-hooks` (issue #1559) lists the built-in hooks the compiled module calls, one per line; a
second command merges that set into the app variant manifest (`VARIANT_MANIFEST`, target property
`TESSERA_APP_VARIANT_MANIFEST`, schema in
[`platform-caps-v1.md`](../specs/platform-caps-v1.md) section 9). The custom command depends on the
TSX/CSS/locales/services/JSON under `ui/`, `src/`, `locales/` and the bundled package, so editing an
imported TSX or stylesheet reruns codegen. Developer classes are scaffolded once into `DEV_DIR` and
never rewritten (ADR-040).

**Attached stylesheets.** A sheet that TSX does not import is listed in `STYLESHEETS` instead of
being read and parsed at startup. A glob expands, sorted, where it stands; an entry that matches
nothing is a configure error; a file may be outside the project root, and editing it reruns codegen.
The app includes `<namespace>_style_tables.hpp` and calls
`AppHost::register_static_stylesheets(<namespace>::kStaticStylesheets)`.

**Developer sources.** The build that scaffolds a class also compiles it. A second fixed-name unit,
`<gen>/<ident>_developer.cpp` (`--developer-unit`), includes every `DEV_DIR/<Component>.cpp` that
neither the target nor a target it links lists as a source (`--compiled-sources`). So
`SOURCES src/App.cpp`, a `file(GLOB ... CONFIGURE_DEPENDS)` of `DEV_DIR`, `target_sources()` in the
same directory and listing nothing all work, and no class is compiled twice. A developer class that
is compiled by a target this one does not link must not sit in `DEV_DIR`. A conditional source
(`$<...:file.cpp>`) counts as listed.

**Bundled components.** When the project's `tessera.json` declares `packages`, `tessera-ui` is copied
into `<root>/packages` and kept current at every configure. `<root>/packages/tessera-ui.stage` records
what was copied (a hash per file, line endings ignored); commit it with `packages/`.

| File in `<root>/packages/tessera-ui` | On update |
|---|---|
| untouched | replaced by the bundled one, or removed when the bundle dropped it |
| new in the bundle | added |
| edited | kept; a warning names it when the bundled one differs from what was copied |
| deleted | stays deleted |
| added by you | left alone |

To take a bundled file back, delete it and its line in the record; to take all of them, delete
`packages/tessera-ui`. A copy made before the record existed is not overwritten where it differs,
because an edit cannot be told from an old version: delete the directory once to start recording.

## 4. vcpkg overlay port

The port lives in [`ports/tessera/`](../../ports/tessera):

- `vcpkg.json` declares the port (`tessera`, version `0.0.1`, MIT, supports `!uwp & !wasm32`,
  host `vcpkg-cmake`) and the license metadata.
- `portfile.cmake` fetches the pinned commit with `vcpkg_from_git` (the main commit that carries
  the package support; bump `REF` for a later release), or, for a local/offline overlay, builds the
  checked-out tree when `TESSERA_PORT_SOURCE_DIR` is set. It
  configures the framework-only GPU-free package (`TESSERA_BUILD_VULKAN=OFF`, tests/PoCs/tools OFF,
  `TESSERA_INSTALL=ON`, and `FETCHCONTENT_FULLY_DISCONNECTED=OFF` so the SHA-pinned third-party
  archives populate under vcpkg's default disconnected FetchContent setting), installs the SDK and
  keeps the package's own `lib/cmake/Tessera` config and `share/tessera/licenses` bundle.

```bash
export VCPKG_ROOT=/path/to/vcpkg
export TESSERA_PORT_SOURCE_DIR=/path/to/Tessera    # local overlay; omit for the pinned fetch
"$VCPKG_ROOT/vcpkg" install tessera --overlay-ports=/path/to/Tessera/ports

cmake -S my_app -B build/vcpkg -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/vcpkg
```

`tessera_codegen` is a host tool: the port builds and installs it under `bin/` beside the package
config, so the consumer's `tessera_add_app()` runs it at build time. Native triplet builds use the
same toolchain; cross builds must build the port with a native host triplet for the compiler and
pass that binary to the consuming build.

## 5. Conan recipe

The root [`conanfile.py`](../../conanfile.py) packages the same GPU-free SDK layout (static
libraries, headers, packages, notices/SBOM, `bin/tessera_codegen`, `bin/tessera_identity`) through
`CMakeToolchain` + `CMake` and publishes the package's own config (`cmake_find_mode = "none"`, so
Conan does not generate a competing `TesseraConfig.cmake`).

```bash
pip install "conan==2.35.0"
conan profile detect --force
conan create . --build=missing -o tessera/*:shared=False

# The consumer recipe in tests/consume/minimal/conanfile.py points CMAKE_PREFIX_PATH at the
# packaged prefix and builds the minimal app:
conan install tests/consume/minimal --build=missing -s build_type=Release -of build/conan
conan build tests/consume/minimal -s build_type=Release -of build/conan
```

The recipe's `package_info()` declares `includedirs = ["include"]`, `libdirs = ["lib"]` and
`bindirs = ["bin"]`; the compiler is a build-host tool in the package prefix, never linked into
the app.

## 6. Static linking, notices and verification

- ADR-012 stays true for consumers: framework and third-party libraries are static archives;
  system components (Vulkan loader/ICDs, X11/Wayland libraries, OS import libraries) stay dynamic.
- Every package layout carries `LICENSE`, `THIRD_PARTY_NOTICES.md`, `THIRD_PARTY_LICENSES.txt` and
  `sbom.spdx.json` under `share/tessera/licenses`; `cmake --install --component licenses` installs
  only those files (see [`packaging.md`](packaging.md)).
- On MSVC, set `CMAKE_MSVC_RUNTIME_LIBRARY` to
  `MultiThreaded$<$<CONFIG:Debug>:Debug>` before adding/finding Tessera; configure fails early if
  the parent uses the dynamic CRT.
- `python -B scripts/check_consume.py` builds/installs the package, checks the installed layout,
  and builds+runs [`tests/consume/minimal`](../../tests/consume/minimal) through both the installed
  package and FetchContent; it also parses the vcpkg/Conan recipe metadata.
  `.github/workflows/consume.yml` runs those on Linux and Windows in both modes, then the vcpkg
  overlay and Conan routes with the real tools. Local `vcpkg`/`conan` executables are optional; the
  script's metadata checks run without them.

## 7. Limits

- The recipe/package builds in the vcpkg and Conan CI routes are GPU-free
  (`TESSERA_BUILD_VULKAN=OFF`, `TESSERA_ENABLE_THORVG=OFF`) to stay within runner time; build the
  same checkout/port with Vulkan/ThorVG enabled for a GPU-capable SDK.
- `Tessera::app_window` exists only when the package was built with `TESSERA_BUILD_VULKAN=ON`
  (native non-cross builds); request `COMPONENTS app` for headless/cpu-only consumers.
- No macOS/Android/iOS package layouts are part of V1 (`AGENTS.md`, platform scope).
