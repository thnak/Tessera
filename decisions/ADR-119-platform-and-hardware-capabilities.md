# ADR-119: Platform and hardware capabilities: compile-time platform and backend, detect-once runtime hardware dispatch, one capability registry, per-ISA build options, variant manifest

- Status: Accepted
- Date: 2026-12-09
- Area: platform
- Issues: none
- Evidence: Accepted (first slices implemented, planned items listed in the ADR): [platform_caps.hpp](../include/tessera/platform/platform_caps.hpp), [capability_requirement.hpp](../include/tessera/platform/capability_requirement.hpp) and the platform sources implement capability detection/dispatch; owner confirmations remain listed.
- Related: [ADR-019](ADR-019-power-aware-runtime.md) (dynamic power state, kept apart from this
  registry), [ADR-020](ADR-020-window-resize-and-lifecycle.md) (HAL: UI code sees metrics, never
  handles), [ADR-050](ADR-050/README.md) (services, `TestApp`), [ADR-049](ADR-049-backend-extensibility.md)
  (backends are built, not discovered), [ADR-102](ADR-102-compute-and-device-dataflow-services.md) (stage
  placement), [platform-caps-v1](../docs/specs/platform-caps-v1.md) (the normative API of this ADR),
  [updates-and-distribution-v1](../docs/specs/updates-and-distribution-v1.md),
  [build-and-packaging](../docs/design/build-and-packaging.md)
- Terms: a **tier** is one specialised implementation of a kernel (an instruction-set level such as
  AVX2); **portable** is the reference tier every kernel has; a **variant** is one build of the engine
  (one OS, one architecture, one set of backends and tiers); the **registry** is
  `tessera::platform::PlatformCaps`.
- History: Proposed (2026-12-09). First slices implemented in the same change; what is not built is marked **Planned** below.

## Context

Three different kinds of "which implementation runs" are mixed in the tree today, and each is decided
differently by accident rather than by rule:

- The OS and the graphics backend are chosen at configure time by CMake (`src/hal/*/CMakeLists.txt`
  picks one implementation file per platform; `TESSERA_BUILD_VULKAN`, `TESSERA_BUILD_D3D12`,
  `TESSERA_BUILD_METAL`, `TESSERA_BUILD_WEBGPU` pick backends). This is the intended pattern, but a
  number of files still carry a branch for another platform (audit below).
- The CPU instruction set is chosen at run time by the one place that has SIMD kernels
  (`src/rendering/image/downscale_kernels*`): CPUID and XGETBV, a probe cached on first use,
  `best_isa()`, and a test that holds every kernel to the portable bytes. That pattern is right and
  was private to the image module.
- Facts a service or a component might need (how much memory, whether a camera exists, what class of
  adapter the renderer got) have no home. A service that needs a camera finds out by failing.

Distribution adds a fourth pressure: stores and installers pick artifacts by ABI, architecture and
declared device features, so the build has to say what each artifact carries.

## Decision

Owner decisions of 2026-12-09, all four proposals approved.

### 1. Platform and graphics backend selection is compile-time

The rule: **the HAL declares an interface (`include/tessera/hal/*`, `src/hal/*`), each platform
provides exactly one implementation (`src/platform/<os>/`), and CMake picks it.** A graphics backend
is a CMake option and a library; the code that is not selected is not compiled. Consequences:

1. Code outside `src/platform/*`, `src/hal/*` and a backend's own directory must not branch on the
   OS (`_WIN32`, `__linux__`, `__APPLE__`, `__ANDROID__`, `__EMSCRIPTEN__`) or on a backend that
   may not be built (`TESSERA_HAS_D3D12`). It asks the HAL, or it is moved behind a HAL seam whose
   implementation CMake selects.
2. A new platform feature adds an interface and per-platform files, never an `#if` ladder in a shared
   file.
3. Allowed exceptions, each stated so the audit has no gray area: (a) compiler and architecture
   *family* macros that choose an intrinsic header or a calling convention (`_MSC_VER`, `__x86_64__`,
   `__aarch64__`), because one universal macOS build compiles both families from one invocation;
   (b) sub-backends that coexist in one platform's binary and are chosen at run time (Linux X11 and
   Wayland: `TESSERA_HAS_X11`, `TESSERA_HAS_WAYLAND`), kept inside `src/platform/linux`; (c) test
   code.

**Audit: what violates the rule today** (found with a search for the macros above outside
`src/platform`, `src/hal` and `include/tessera/hal`; not refactored here, and each is a candidate
slice, not a defect report):

| Location | Branch | Direction |
|---|---|---|
| `src/diagnostics/memory.cpp` | `_WIN32` / `__APPLE__` / else, three times in one file | process-memory probe per platform behind a `diagnostics` seam |
| `src/diagnostics/crash_capture_posix.cpp` | `__APPLE__` and `__ANDROID__` inside the POSIX file (8 sites) | split macOS and Android signal/Mach specifics into per-platform files |
| `src/app/system_motion.cpp`, `src/app/accessibility_host.cpp` | `_WIN32` in the app layer | a HAL query for system motion; accessibility bridge chosen by CMake |
| `src/app/window_internal.hpp` | `TESSERA_HAS_D3D12` in the app layer (a backend that may not be built) | the window driver asks the RHI for its presenter, not the backend by macro |
| `src/harness/stdio_transport.cpp`, `src/harness/frame_capture.cpp` | `_WIN32` | per-platform transport files |
| `src/dbus/auth.cpp`, `unix_transport.cpp`, `address.cpp` | `__linux__` in a module that is Linux-only | module added only for Linux by CMake, guards removed |
| `src/ui/accessibility/uia_apartment_stub.cpp` and the other `uia_*` files | `_WIN32` guard inside files CMake already selects | drop the guard, rely on the selection |
| `src/appfw/sqlite/sql_connection.cpp` | `__EMSCRIPTEN__` | the Wasm VFS choice moves to a per-platform file |
| `include/tessera/appfw/secret_store_wincred.hpp`, `net_winhttp_map.hpp` | Windows-specific public headers with a `_WIN32` guard | move to `src/appfw/windows` private headers |
| `include/tessera/detail/cache_line.hpp`, `aligned_alloc.hpp` | `__APPLE__`/`_MSC_VER` in a public header | allowed by exception (a), listed so the next reader knows it was weighed |

The code that already follows the rule, and is the model: `src/hal/clipboard`, `filesystem`, `timer`,
`surface`, `window` (CMake selection of `src/platform/*` files), and the backends under
`src/rendering/backend`.

### 2. Hardware selection is detect-once, then runtime dispatch

CPU instruction set, adapter class and codecs are properties of the machine, not of the build target,
so one binary carries several implementations and picks at run time, modeled on
`best_isa()`/`isa_supported()` of the downscale kernels. The rules every dispatcher obeys:

1. **Every tier produces identical output.** *Portable is the reference*: the plain loop, integer or
   defined-rounding arithmetic, no tier-dependent rounding. A tier that cannot match byte for byte is
   not a tier, it is a different feature with its own capability flag.
2. **A test holds each tier to the reference** (the downscale test is the template), including a build
   that has the tier compiled out (decision 4).
3. **Detect once.** Probes (CPUID, XGETBV, OS support for the wide registers, adapter properties) run
   at the first query; the result is immutable; a dispatcher never probes by itself.
4. **Env override.** `TESSERA_FORCE_PORTABLE=1` (any value except empty or `0`), read when the registry is first
   queried, makes every dispatcher take its portable tier. It is for bisecting a suspected kernel bug
   in the field and for the test that proves decision 2; it is not a performance knob.
5. A dispatcher that needs a tier must name it as *available* (`PlatformCaps::isa_usable`), which is
   true only when the build carries it, the CPU and OS can run it, and nothing forces portable.

### 3. One capability registry

`tessera::platform::PlatformCaps` (`include/tessera/platform/platform_caps.hpp`, implemented in
`src/hal/caps`): CPU architecture, hardware ISA set, logical cores, memory class (low below 3 GiB, mid
below 8 GiB, high), GPU class (none, software, virtual, integrated, discrete), and availability flags
for clipboard, audio output, audio input and camera. Rules:

- **Immutable facts only.** Detected once at the first query. Power state, thermal state, window
  focus and anything that changes while the app runs stay in their own channels (ADR-019,
  `display-aware-rendering`); the registry never changes after detection except one value, below.
- **The GPU class is published, not probed.** It is only known once a device exists, so the render
  backend publishes it once (`publish_gpu_class`, first publication wins); the Vulkan backend does
  today.
- **No allocation on query paths.** `platform_caps()` returns a small struct by value (no lock after the
  first call, no heap); `isa_usable` is a bit test.
- **Three-valued flags.** `unknown` means no detection exists yet (audio, camera today) and passes a
  requirement; only `absent` fails one. Where a flag is known it is the HAL's own answer ("an
  implementation exists in this build"), not a probe of a device.
- **Services declare requirements.** `ServiceRegistration::capabilities` is a
  `CapabilityRequirement` (tiers, minimum GPU class, minimum memory class, clipboard/audio/camera);
  `ServiceRunner::add` refuses an unmet one with `ServiceErrorCode::CapabilityUnmet`, and the composition root skips an optional
  service and fails a required one. The refusal happens at registration, so a service is never half-registered.
- **Tests inject fakes.** `testing::ScopedPlatformCaps` and `testing::TestAppWithCaps` (with `provide_requiring`) replace
  what `platform_caps()` reports. An injection can *narrow* what executes and never *widen* it
  (`isa_can_execute` also consults the real hardware), so a fake claiming AVX-512 cannot make the
  host run an instruction it lacks.

### 4. Compile flags drop whole branches; a minimal preset

CMake options `TESSERA_ISA_SSE2`, `TESSERA_ISA_AVX2`, `TESSERA_ISA_AVX512`, `TESSERA_ISA_NEON`
(all ON) define the tiers a build carries (`compiled_isas()`); an OFF tier's kernels are not compiled
and dispatch falls back to the next tier that remains, down to portable. Backend options
(`TESSERA_BUILD_VULKAN` and the rest) already do the same for backends. The `minimal` preset turns
every tier and the Vulkan backend off: the smallest native configuration, and the shape a Wasm or
embedded build starts from. **The option-off path is proven in every ordinary CI run**, not only in a
dedicated lane: `image_downscale_isa_off` links a copy of the dispatcher compiled with every tier
dropped, requires it to dispatch to portable, and holds it to the reference bytes. The `minimal`
preset is the CI-matrix entry to add (Planned: a Linux job running `cmake --preset minimal` and its
tests; the registry makes it a one-line job, the owner adds it to the workflow budget).

### 5. Smart installation and store shipping

Three tiers of "which artifact" map to three mechanisms, so the engine never ships a decision the
store or the CPU can make better:

| Tier | Chosen by | Mechanism | Example |
|---|---|---|---|
| Platform and architecture | the store or installer, before download | separate artifacts, one variant each | Android ABI splits, MSIX per-architecture packages, macOS universal or thin, a `.deb` per arch |
| Graphics backend | the build (compile-time, decision 1) | one variant per backend set, only when a store must gate on it | Vulkan-only Android build, Metal-only Apple build, WebGPU Wasm |
| ISA tier and hardware class | the program, at first query | runtime dispatch inside one artifact | AVX2 or AVX-512 kernels inside the x64 build |

How each distribution maps:

- **Android.** Native libraries per ABI (`android/app/build.gradle.kts` ships `arm64-v8a` and
  `x86_64`); the app bundle lets Play deliver only the matching ABI. arm64-v8a has NEON in its
  baseline (no run-time tier); x86_64 carries SSE2/AVX2/AVX-512 tiers with run-time dispatch. Vulkan
  is the backend; the manifest's `uses-feature` for the Vulkan level is generated from the variant
  manifest (Planned) so the store hides the app from devices without it.
- **Windows (MSIX/AppX).** One package per processor architecture (`x64`, `arm64`) and a bundle; the
  x64 package carries the ISA tiers with run-time dispatch. The backend set (Vulkan, D3D12) is one
  package unless the store listing must differ.
- **macOS and iOS.** macOS ships a universal binary (x86_64 + arm64 slices; each slice has its own
  tiers: x86_64 SSE2/AVX2 dispatch, arm64 NEON baseline) or thin per-architecture builds when size
  matters; iOS is arm64 thin, app thinning delivers the slice. Metal is the only backend.
- **Linux.** A package per architecture (`amd64`, `arm64`; deb, rpm, Flatpak, AppImage). Tiers
  dispatch at run time. A whole-app `x86-64-v3` variant (compiled with AVX2 as baseline) is a
  possible second package where the distro supports hwcaps selection; it is a size/speed trade and
  is not built (Planned, only if measurement shows dispatch overhead matters).
- **Wasm.** One artifact per feature level: a SIMD build and a non-SIMD build, chosen by the loader
  with `WebAssembly.validate` feature detection, plus WebGPU as the only backend.

**The variant manifest.** Each build writes `tessera-variant.json` (schema `tessera.variant/1`,
`cmake/tessera_variant.cmake`, installed to `share/tessera`) listing the variant's OS,
architecture, backends, ISA tiers and optional features. It records configure-time facts only (no
clock, no host path), so a store pipeline or installer can label, select or reject a variant without
running the binary, and a release rehearsal can diff the manifests of two builds. **Implemented**:
emission and a ctest that checks it; an app variant manifest generated by `tessera_add_app()` after
`tessera_codegen --used-hooks` copies the engine facts and adds the sorted `"hooks"` set of built-in
hooks the app uses (#1559, [platform-caps-v1](../docs/specs/platform-caps-v1.md) section 9).
**Planned**: embedding it in the package archive and the release ledger entry
(`scripts/gen_release_manifest.py`, [updates-and-distribution-v1](../docs/specs/updates-and-distribution-v1.md)),
using the hook set to choose the smallest variant, and generating store declarations (Android
`uses-feature`, MSIX capabilities) from it.

### 6. ADR-102 stage placement

Recorded, not implemented here: a compute stage (CPU reference, RHI compute, a user library) is
placed by a **declared priority list, first available wins**. "Available" is
`satisfies(platform_caps(), stage.requirement)`, the same predicate services use, so the placement
needs no second capability vocabulary. The implementation belongs to ADR-102.

## Consequences

- One place answers "can this machine do X", testable on any host by injection.
- The SIMD probe moved out of the image module; `downscale_kernels` keeps its public functions
  (`best_isa`, `isa_supported`, `downscale_box_with`) and its output is unchanged and still held to
  the reference.
- `ServiceErrorCode` gained `CapabilityUnmet`; `TestApp` itself is untouched (it is at the 500-line limit), so the seam is the derived `TestAppWithCaps`.
- `tessera_appfw_core` now links the small `tessera_hal_caps` library (no window, GPU or OS libraries beyond
  the C runtime).
- The registry is process-global. `best_isa()` no longer caches its answer (it is a few bit tests), so
  injection takes effect immediately.

## Alternatives considered

- **Run-time platform and backend selection.** Rejected by the owner: carries dead code and a larger
  attack and size surface; the static link rule (no plugin ABI) already favors compile-time choice.
- **Compile each translation unit with `-march=native` / a single baseline.** Rejected: one artifact
  per CPU generation is a store and support cost; run-time dispatch inside one artifact is what the
  downscale kernels already prove.
- **Probe in each module.** Rejected: duplicates CPUID and XGETBV handling (the part that is easy to get
  wrong), and no test can fake it.
- **Make `unknown` fail requirements.** Rejected for now: audio and camera have no detection, so every
  such requirement would fail. Revisit when detection exists.

## Decisions taken without the owner (to confirm)

1. Memory bands: low below 3 GiB, mid below 8 GiB, high otherwise (installed physical memory; a
   container or cgroup limit is not read).
2. `unknown` passes a requirement; only `absent` or a lower class fails.
3. The override variable is `TESSERA_FORCE_PORTABLE`, read once, at first query.
4. Clipboard availability means "a HAL backend exists in this build" (Windows and Android today).
5. The registry lives in `src/hal/caps` with per-OS probe files in `src/platform/{windows,linux}`
   (the POSIX file also serves macOS, iOS, Android and Emscripten).
6. Only the Vulkan backend publishes the GPU class so far.
7. `TESSERA_ISA_NEON` exists though no NEON kernel does yet, so the option name is stable.

## Follow-up

- **Planned:** CI job for the `minimal` preset; D3D12, Metal and WebGPU publish the GPU class; audio
  and camera detection as those HALs land; shrink the audit table above one row per slice; embed
  `tessera-variant.json` in the package and the release ledger; store declarations generated from it;
  codec availability (`webp`, `jpeg` decoders chosen at run time) as flags; the ADR-102 placement.
- A second real dispatch conversion was looked for and none exists: the downscale kernels are the only
  CPUID or intrinsics code in the repository.
