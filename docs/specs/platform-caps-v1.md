# Platform capabilities v1

Status: first slices implemented ([ADR-119](../../decisions/ADR-119-platform-and-hardware-capabilities.md));
sections 8 and 9 list what is **Planned**.

The capability registry, the hardware-dispatch contract, the build options that drop tiers, and the
build variant manifest. Rationale and alternatives are in the ADR; this file is the normative API.

## 1. Scope

In: immutable facts about the machine (CPU tiers, memory class, adapter class, feature flags), how a
dispatcher uses them, how a service declares what it needs, how a test fakes them, and what a build
says about itself. Out: dynamic state (power, thermal, focus: [ADR-019](../../decisions/ADR-019-power-aware-runtime.md)),
permission state ([permissions-v1](permissions-v1.md)) and the platform HAL itself ([hal](../design/hal.md)).

## 2. Types

Headers under `include/tessera/platform/`, library `tessera_hal_caps` (`src/hal/caps`).

| Type | Values |
|---|---|
| `Isa` | `portable, sse2, avx2, avx512, neon, wasm_simd128` |
| `IsaSet` | a bitmask of `Isa`: `has, with, intersect, missing, empty` (all `constexpr`) |
| `CpuArch` | `unknown, x86_64, arm64, wasm32` |
| `GpuClass` | `unknown, none, software, virtual_gpu, integrated, discrete` (ordered: larger is more capable) |
| `MemoryClass` | `unknown, low, mid, high` (ordered); installed physical memory: low below 3 GiB, mid below 8 GiB |
| `Availability` | `unknown, absent, present` |
| `PlatformCaps` | `arch, hardware_isas, force_portable, logical_cores, memory, gpu, clipboard, audio_output, audio_input, camera` and `isa_usable(Isa)` |
| `CapabilityRequirement` | `isas, min_gpu, min_memory, clipboard, audio_output, audio_input, camera`; the defaults require nothing |

`compiled_isas()` is the set of tiers this binary carries kernels for (section 6).

## 3. Queries

| Call | Meaning |
|---|---|
| `platform_caps()` | the injected caps while a test holds a `ScopedPlatformCaps`, otherwise the detected ones; by value |
| `detected_platform_caps()` | the real machine, ignoring injection |
| `isa_can_execute(isa)` | whether code may execute a tier now: `platform_caps().isa_usable(isa)` **and** the real hardware agrees. Injection narrows, never widens |
| `satisfies(caps, need)`, `capability_gaps(caps, need)` | the requirement predicate and the bit set of unmet fields (`CapabilityGap`) |
| `publish_gpu_class(gpu)` | the render backend's one-shot publication; the first wins; ignored while caps are injected |

Rules: detection runs at the first query, on any thread, once (a function-local static); every query
is allocation-free and lock-free after that; the result of `platform_caps()` is a copy, so a
concurrent `publish_gpu_class` cannot tear it. `isa_usable(isa)` is true for `portable`, and for another tier only
when the build carries it (`compiled_isas`), the CPU and OS can run it (`hardware_isas`) and
`force_portable` is false.

Requirement semantics: a tier in `isas` must be usable; `min_gpu` fails when the known class is lower
(`unknown` passes); `min_memory` likewise; a flag fails only on `absent` (`unknown` passes). Where a
flag is known it means a HAL implementation exists in this build (`clipboard`: Windows and Android
today).

## 4. Detection

- **x86-64**: SSE2 is the baseline; AVX2 needs the CPUID bits **and** OS-enabled YMM state (XGETBV);
  AVX-512 needs F and BW plus OS-enabled ZMM and opmask state. (`src/hal/caps/cpu_x86.cpp`.)
- **AArch64**: NEON is baseline. **Wasm**: `wasm_simd128` only when compiled with SIMD. Other
  architectures: no tier, so every dispatcher is portable.
- **Memory**: `GlobalMemoryStatusEx` on Windows, `sysconf(_SC_PHYS_PAGES)` elsewhere; 0 (unknown) when
  the platform cannot say. Container limits are not read. **Cores**: `std::thread::hardware_concurrency`.
- **Per-OS files are chosen by CMake** (`src/hal/caps/CMakeLists.txt`): `src/platform/windows/caps_probe_win32.cpp`
  or `src/platform/linux/caps_probe_posix.cpp`.
- **GPU class**: published by the backend once a device exists. Vulkan maps `VkPhysicalDeviceType`
  (a CPU or software ICD such as lavapipe is `software`).

## 5. Dispatch contract

A kernel with tiers follows [ADR-119](../../decisions/ADR-119-platform-and-hardware-capabilities.md) decision 2:

1. `portable` exists and is the definition of the output; every tier produces identical output.
2. The dispatcher asks `isa_can_execute` (or `isa_usable` for pure selection logic), never CPUID.
3. A test runs every available tier against an independent reference, plus the dispatcher under
   forced-portable and narrowed fake caps (`tests/unit/platform_dispatch_tests.cpp`).
4. `TESSERA_FORCE_PORTABLE=1` (any value but empty or `0`) makes `force_portable` true and so every
   dispatcher portable. Read once. A bug report that disappears with it points at a tier.

The one dispatcher today is the box downscale (`src/rendering/image/downscale_kernels.*`):
`best_isa()`, `isa_supported()` and `downscale_box_with()` keep their meaning and forward to the
registry; its bytes are unchanged.

## 6. Build options

| Option | Default | Effect when OFF |
|---|---|---|
| `TESSERA_ISA_SSE2` | ON | no SSE2 kernels (x86-64 only) |
| `TESSERA_ISA_AVX2` | ON | no AVX2 kernels |
| `TESSERA_ISA_AVX512` | ON | no AVX-512 kernels |
| `TESSERA_ISA_NEON` | ON | no NEON kernels (none exist yet; the name is reserved) |

The options become `TESSERA_ISA_*=0/1` compile definitions carried PUBLIC by `tessera_hal_caps`, so no
two translation units of one binary can disagree. A dropped tier's kernels are compiled out and
`compiled_isas()` omits it; dispatch uses the next tier that remains. Backend options
(`TESSERA_BUILD_VULKAN`, `_D3D12`, `_METAL`, `_WEBGPU`) do the same for backends.

**`minimal` preset** (`cmake --preset minimal`, `cmake --build --preset minimal`, `ctest --preset minimal`):
every ISA tier OFF, Vulkan OFF, no PoCs, no ThorVG. The smallest native configuration that builds and
passes its unit tests; a Wasm or embedded build starts from it.

**Proof the options-off path works, in every build**: `image_downscale_isa_off` runs the downscale
test against a copy of the dispatcher compiled with every tier dropped (`tessera_hal_caps_noisa`,
`tessera_image_noisa`) and requires portable dispatch and reference bytes. `platform_caps_forced_portable`
and `platform_dispatch_forced_portable` run with `TESSERA_FORCE_PORTABLE=1`.

## 7. Testing seam

`include/tessera/testing/fake_platform_caps.hpp`: `ScopedPlatformCaps` (RAII, nestable, process-wide, install
before other threads query) and `fake_desktop_caps()` (x86-64, SSE2+AVX2, 8 cores, high memory,
discrete GPU, every flag present). `test_app_caps.hpp`: `TestAppWithCaps`, a `TestApp` whose fake caps are
installed before it is built and removed after it is gone (base-from-member; `TestApp` itself is unchanged).
`provide_requiring<T>(impl, requirement)` registers a service with requirements; an unmet one is
refused with `CapabilityUnmet` and leaves no registration behind. A fake that claims a tier the host
lacks cannot make a kernel run (section 3).

## 8. Services

`ServiceRegistration::capabilities` holds the requirement; `ServiceRunner::add` returns
`ServiceErrorCode::CapabilityUnmet` for an unmet one. The composition root decides: skip an optional
service (and the UI falls back), fail a required one. **Planned**: declaring requirements in
`ui/services.json` ([services-manifest-v1](services-manifest-v1.md)) so generated bases carry them and
`required_services()` reports an unmet capability at startup.

## 9. Build variant manifest

`cmake/tessera_variant.cmake` writes `<build>/tessera-variant.json` at configure time and installs it to
`share/tessera/`. Facts known at configure time only; no clock, no host path.

```json
{
  "schema": "tessera.variant/1",
  "version": "0.0.1",
  "os": "linux",
  "arch": "x86_64",
  "backends": { "vulkan": true, "d3d12": false, "metal": false, "webgpu": false },
  "isa": { "portable": true, "sse2": true, "avx2": true, "avx512": true, "neon": false },
  "features": { "thorvg": true, "sqlite": false, "tracing": true }
}
```

`os` is the lowercased CMake system name (`web` under Emscripten), `arch` is `x86_64`, `arm64` or `wasm32`.
An ISA tier that does not exist for the architecture is `false` whatever its option says. The
`variant_manifest` ctest parses the file and checks it against the configured options.

An **app variant manifest** uses the same schema and records the engine build facts above plus one
additive field, `"hooks"`:

```json
{ "hooks": ["useEffect", "usePressFeedback", "useState"] }
```

`hooks` is the sorted, unique set of built-in hook names the app's compiled sources use (issue
#1559). It contains the source spelling of every built-in hook a component body calls (a core hook,
a manifest hook or a shim hook such as `useQuery`/`useTimeout`) and every canonical hook a shim or
an expanded custom-hook body produced, including components imported from package roots. A project
declared custom hook is not a built-in hook and is not listed; its expanded canonical hooks are.
`tessera_codegen --used-hooks FILE` writes the set one name per line after a clean run, and
`tessera_add_app()` merges it into `<current binary dir>/tessera-variant.json` (or the
`VARIANT_MANIFEST` argument, recorded as target property `TESSERA_APP_VARIANT_MANIFEST`) with
`cmake/tessera_app_variant.cmake`, copying the engine build's manifest as the template
(`TESSERA_VARIANT_MANIFEST` from `TesseraConfig.cmake`, or the codegen target's property in a
checkout). The app manifest is checked
by the same schema rules; the engine build manifest itself has no `hooks` member. **Planned**:
embedding the manifest in the package archive and the release ledger entry, using the hook set to
select the smallest variant/store package, and generating store declarations from it (Android
`uses-feature`, MSIX capabilities). Store mapping: see the ADR, decision 5.

## 10. Status

| Part | State |
|---|---|
| Registry, detection (x86-64 tiers, memory, cores, clipboard flag), env override, requirements | Implemented |
| Fake-caps seam (`ScopedPlatformCaps`, `TestAppWithCaps`), runner-level requirement check | Implemented |
| Downscale dispatch through the registry; option-off proof; `minimal` preset | Implemented |
| Vulkan publishes the GPU class | Implemented |
| Variant manifest emission and check | Implemented |
| D3D12, Metal, WebGPU publish the GPU class; audio, camera, codec flags | Planned |
| `minimal` preset as a CI job; manifest in package and ledger; store declarations | Planned |
| Requirements in `services.json`; ADR-102 stage placement | Planned |
