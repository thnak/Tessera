# Metal backend

Native Metal backend for macOS and iOS. **No MoltenVK**: this is the Metal API directly, in
Objective-C++ confined to `src/rendering/backend/metal/`. Decision:
[ADR-053](../../../decisions/ADR-053-native-metal-backend.md). Design (synchronization, resource
lifetime, presentation): [`docs/design/gpu/metal-backend.md`](../../../docs/design/gpu/metal-backend.md).

## Status

**Tier 2 in-tree.** Implemented and **verified on real Apple hardware**: the device, buffers,
textures, render targets, command list, pipelines from MSL, and the `CAMetalLayer` swapchain all
build with AppleClang and pass the backend conformance suite on a `macos-latest` runner.

What that does *not* mean: the conformance suite checks the RHI contract, not pixels. No frame has
been presented to a window, and the design note's **verify** items (bounded
`waitUntilSignaledValue:` on the OS floor, an errored command buffer running its completed handler,
drawable/frame-slot deadlock) are still open. See "Known gaps".

Nothing here is a V1 deliverable: macOS and iOS are post-V1
([AGENTS.md](../../../AGENTS.md#v1-platform-scope-and-ci-policy)), so this is a contract to build
against.

## RHI version

Implements **RHI 1.8** (`rhi::kRhiVersion`), declared with a `static_assert` on
`rhi::kRhiVersionMajor` in `src/metal_device.mm`. RHI 1.8 added `Backend::Metal` itself.

## Platforms

- macOS 13 and later, iOS 16 and later (provisional floor; ADR-053 decision 1).
- Apple silicon and Intel Macs. Storage modes follow the design note's section 4.1: CPU-written
  buffers are `Shared`, GPU-only textures and render targets are `Private`, and `Managed` is never
  chosen.

## Building

The backend is off by default and in no preset. It needs an Apple platform, the Metal SDK, and
`TESSERA_SHADER_CROSS=ON` (the MSL shader table is built from the cross-compile path):

```bash
cmake -S . -B build/metal \
  -DCMAKE_BUILD_TYPE=Release \
  -DTESSERA_BUILD_METAL=ON \
  -DTESSERA_SHADER_CROSS=ON \
  -DTESSERA_BUILD_VULKAN=OFF \
  -DTESSERA_BUILD_POC=OFF
cmake --build build/metal --parallel 4
```

`TESSERA_BUILD_METAL=ON` on a non-Apple host is a configure error, not a silent skip: the device
half is Objective-C++ against `<Metal/Metal.h>`.

Without `TESSERA_SHADER_CROSS=ON` the MSL table is empty and `create_pipeline` fails with a clear
error rather than drawing nothing. That is deliberate: a Metal build with no shaders is not a
working build, and a silent empty pipeline would be much harder to diagnose.

The mapping half (`tessera_metal_mapping`) builds on **every** host, so its unit test runs in the
ordinary Windows and Linux ctest:

```bash
ctest --test-dir build/dev -R "metal_mapping|retire_queue" --output-on-failure
```

## Layout

| Path | What it is |
|---|---|
| `include/tessera/rendering/metal/metal_mapping.hpp` | RHI -> Metal descriptor mapping. API-free: no `<Metal/Metal.h>`, no Objective-C. |
| `include/tessera/rendering/metal/metal_shader_registry.hpp` | The MSL shader table. API-free. |
| `include/tessera/rendering/metal/metal_device.hpp` | The device factory. Plain C++: no `id<...>`, no `NS*`. |
| `src/metal_mapping.cpp` | The mapping tables, built everywhere. |
| `src/metal_shader_registry.cpp` | The MSL table, built everywhere. |
| `src/metal_device.mm` | Device, buffer, texture, render target. Objective-C++ with ARC. |
| `src/metal_command_list.mm` | Command recording: render/blit encoders, submission, completion. |
| `src/metal_pipeline.mm` | Pipelines from MSL, blend state, vertex layout. |
| `src/metal_swapchain.mm` | `CAMetalLayer`, acquire, present, resize. |
| `src/metal_internal.hpp` | Private to `src/`: the one place Metal types are allowed in a header. |
| `cmake/embed_msl.cmake` | Build-time MSL embedding (a configure-time read fails on a clean tree). |

Objective-C objects are held with ARC inside `src/` and never appear in a header outside this
directory (design note section 4).

## How the mapping stays honest

`metal_mapping.hpp` pins Metal's documented numeric enumerator values so the mapping can be tested
without a Metal toolchain. `src/metal_device.mm` then `static_assert`s each pinned value against the
SDK's own enumerator. A wrong number is therefore a compile error on a Mac and a test failure
everywhere else, rather than a silently wrong pixel format at run time.

## Known gaps

- **Frames have been presented only in a guest.** `tools/poc/metal_window_probe` opens an NSWindow
  and presents frames through the swapchain in three modes: `clear`, `triangle` (the
  `storage_probe` program, which exercises a pipeline, a storage buffer and a draw) and `blit`
  (`blit_target` into the swapchain image). In a macOS 26.7 x86-64 guest whose GPU is reims-vgpu
  (Metal translated to Vulkan, not Apple hardware) each mode presented every frame with no error,
  device Ready, and the window's centre pixel, read from outside through WSM's frame dump, matched
  what was drawn. The tool reads no pixels itself and needs a window server, so it is not a ctest
  entry. The conformance suite still opens no window and checks no pixels.
- `blit_target` into a swapchain image is untried on a real Metal driver: the layer is created with
  `framebufferOnly = YES`, which Metal does not allow as a blit destination. The guest raised no
  error, but the device reports no copy-present support, so the frame path should never take it.
- The design note's **verify** items are still open: the bounded `waitUntilSignaledValue:` floor on
  macOS 13 / iOS 16, an errored command buffer reliably running its completed handler, and a frame
  slot and drawable not deadlocking when their counts differ.
- The MSL is compiled with `newLibraryWithSource:` at pipeline creation. That is once per pipeline,
  not per frame, and the source is a build-time artifact - but a precompiled metallib would remove
  the cost entirely and needs the Metal toolchain on the build host.
- **Texture arrays** (RHI 1.7) are implemented: `texture_array_capacity()` is 16 (Metal's per-stage sampler limit) when the `batched2d_array` MSL is embedded, the program is cross-compiled from `batched2d.frag` with `TESSERA_TEXTURE_ARRAY`, and `texture_array_metal` draws a two-texture scene in one draw, byte-identical to the one-set path. Every texture and sampled target now also binds its own sampler state (filter, address mode, mip chain), which the backend did not set before. Metal checks a push-constant block against the pipeline's size exactly, so a Metal `batched2d` descriptor uses `sizeof(Batched2DPushConstants)`, not Vulkan's larger glass-block range.
- **Image parity** (issue #245): Metal is an arm of `gpu_backend_parity` and renders the harness's eight batched2d scenes deterministically. `metal::batched2d_pipeline_desc()` (`metal_pipeline_desc.hpp`) builds the renderer's pipelines. The scenes are compared with the committed lavapipe references in `tests/golden/gpu/parity/reference` (a Linux ctest, `gpu_backend_parity_committed_reference`, fails if lavapipe stops rendering exactly those images).
- **Compute** (issue #946) is implemented: `supports_compute()` is true, kernels are MSL registered in `metal_shader_registry` and run by `compute_conformance_metal` (indirect dispatch, buffer atomics, shared-memory scan; passes in the WSM guest). The only kernel is the conformance one, hand-written in `shaders/compute_conformance.metal`; production compute shaders would be cross-compiled like the render ones. In the WSM guest that test's process faults at exit after printing `ok` (not seen with render-only runs); the hosted macOS job is the arbiter. `copy_buffer` and `copy_buffer_to_texture` are blits; `buffer_texture_copy_metal` reads the texture back as pixels (staging and storage sources, pitch and offset, ordering, refused misuse).
- `supports_dual_source_blend()` reports **false** until the pipeline path proves the second
  fragment output per device. The documented fallback is grayscale coverage, so a caller is correct
  either way; reporting true without the proof would produce an undefined blend.
- `supports_storage_buffers()` reports **true** (RHI 1.12, ADR-068): `bind_storage_buffer` sets the
  buffer at the program's fragment `[[buffer(n)]]` slot, recorded per program in the MSL registry and
  checked against the generated MSL by `metal_shader_registry_tests` (design note section 4.2).
  `supports_analytic_gradients()` stays **false**: no Metal test renders a gradient quad yet, so the
  banded fallback remains.
- `recover()` is not implemented: a lost device reports `NotSupported` and the caller recreates it.
- No `MTLHeap` and no untracked resources (ADR-053 decision 3).
- Mip-chain generation is not implemented: `supports_texture_mipmaps()` reports **false**, so a
  caller samples the single level, which is the documented correct fallback. Flip it to true in the
  same change that records the downsample passes.
- A swapchain image used to be a second concrete `RenderTarget` type that the command list downcast
  to `MetalRenderTarget`, and it was presented with a direct `[drawable present]` after commit.
  Both are fixed (the image is a `MetalRenderTarget` carrying its drawable; the command buffer
  encodes `presentDrawable:` before commit). The probe exercised that path.
- GPU timestamps are not implemented, so `timestamp_capability()` reports the CPU fallback and the
  conformance suite skips its timestamp round-trip check.

## Tests

- `tests/unit/metal_mapping_tests.cpp` — every mapping, the pinned numeric values, the storage-mode
  policy and both blend states (which must match the Vulkan backend exactly). Runs on every host.
- `tests/unit/metal_shader_registry_tests.cpp` — the MSL table, in both the populated and the empty
  configuration. Runs on every host.
- `tests/unit/retire_queue_tests.cpp` — the shared retire rule the backend uses, with a fake
  completion source.
- `gpu_conformance --backend metal` — the backend conformance suite (ADR-049). Registered on every
  lane; it skips with a named reason where no Metal device exists, and a skip is not a pass. Its
  `storage_buffer_bind` check renders the `storage_probe` program (a fullscreen triangle whose
  fragment stage reads one storage buffer) and reads the colour back.

## CI

The `metal` job in [`.github/workflows/macos.yml`](../../../../.github/workflows/macos.yml) is the
only lane that compiles the Objective-C++ device half. It installs `shaderc` and `spirv-cross` from
Homebrew (the MSL table needs them), configures with `TESSERA_BUILD_METAL=ON` and
`TESSERA_SHADER_CROSS=ON`, then builds **only** the four targets it tests:

```bash
gh workflow run macOS --ref <branch> -f metal_only=true
```

`metal_only=true` skips the workflow's full-tree `macos` job, which has nothing to do with Metal and
costs minutes of macOS runner time. The job is **opt-in** (`workflow_dispatch` only) rather than
nightly: this backend is post-V1 and advisory, so it must not spend macOS minutes on the nightly
run. A nightly cadence is right once the backend has an owner and a passing conformance run
(ADR-053 slice 4).

It does not claim Tier 1: a hosted runner's GPU may not match hardware, so pixel goldens still come
from lavapipe and Metal is checked against `tolerance.json` only (ADR-009, ADR-053 decision 3).

The Windows and Linux lanes build the API-free half and unit-test it, and syntax-check the `.mm`
files against a stub Metal header. That catches type and selector errors but proves nothing about
linking or behaviour, so a green Windows/Linux run is not evidence that the backend works.

### What the macOS lane actually catches

It has already paid for itself. Four defects were invisible to the Windows and Linux lanes and were
only found by compiling with AppleClang and libc++:

1. `metal_mapping.cpp` used `std::string` without including `<string>` — MSVC and libstdc++ pull it
   in transitively, libc++ does not.
2. `-Wunused-parameter` on `supports_sample_count`'s format argument.
3. `-Wunused-private-field` on `MetalSwapchain::device_`.
4. `-Wunused-private-field` on `MetalCommandList::current_target_`.

Two of those (`<string>`, and `conformance_backend.cpp` including only `metal_device.hpp` while
calling `has_msl_shaders()`) are include-graph holes that no amount of stub checking would find,
because the stub headers are self-contained. The unused-field and unused-parameter warnings are
Clang-only diagnostics that MSVC does not report.
