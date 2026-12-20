# Direct3D 11 backend

The reduced-feature backend for old Windows devices ([ADR-150](../../../decisions/ADR-150-d3d11-and-old-device-fallback.md)).
It sits beside the D3D12 backend ([d3d12-backend.md](d3d12-backend.md)) behind the same RHI, builds
only with `TESSERA_BUILD_D3D11=ON` on Windows, and lives in `src/rendering/backend/d3d11`. Public
header: `tessera/rendering/d3d11/d3d11_device.hpp` (no COM types).

## Scope

- Feature level **11_0** is the floor; 11_1 is used when present. Hardware adapters are tried in
  high-performance order (DXGI 1.6) or enumeration order, then WARP.
- `desc.validation` requests the D3D11 debug layer and drops it when Graphics Tools is missing.
  Queued warnings and errors print to stderr at `wait_idle` and device teardown.
- Anything not implemented is reported through the RHI's `supports_*` queries (false) or throws
  `std::runtime_error` naming the missing slice. No stub that silently does nothing.

## Slices

| Slice | Content | State |
|---|---|---|
| 1 | Device, adapter selection, buffers (CPU-visible staging), 2D textures (`write`, `write_region`, initial pixels), device status and identity | done; `d3d11_backend` test on hardware |
| 2 | 1-sample color render targets, command list (clear, copy to buffer, region copy, buffer to texture, completion query) | done |
| 3 | HLSL (SM5) via the SPIR-V cross-compile path, `batched2d`/`glass_blur`/`storage_probe` pipelines, push constants as a dynamic constant buffer, blending (not dual-source), draws, sampled images and targets, storage buffers (raw SRV), conformance suite, parity arm | done; conformance 12/12 and 7 of 8 parity scenes match |
| 4 | DXGI swapchain (flip model, blt fallback), copy present, resize in place, app window driver (`WindowDeviceOptions::backend = D3D11`, guibench `--d3d11`) | done; `d3d11_swapchain` test and guibench presenting 60 frames on the RTX 4060 |
| 5a | Mip chains (`GenerateMips`, immutable), 4x MSAA targets, textures and pipelines (resolve at pass end) | done; guibench presents with the AA policy on |
| 5b | `blit_target` as a fullscreen draw (`shaders/blit.hlsl`) and scaled present, dual-source LCD text (`batched2d_lcd` DXBC, SRC1 blend), GPU timestamps (disjoint queries), memory statistics with DXGI budgets | done; conformance 12/12 with no skips |

Compute and the draw-3D seam are not planned (ADR-150 item 4). Not applicable on D3D11: a pipeline
cache blob (no pipeline state objects), so `load_pipeline_cache` keeps its default.

## Slice 1-2 decisions

- **Buffers are STAGING.** The RHI `Buffer` is CPU readable and writable; nothing binds it yet, so
  one host-visible kind serves every usage. Slice 2 adds a GPU-side twin for vertex, index, uniform
  and storage buffers.
- **Textures are DEFAULT usage with a shader-resource bind**, updated with `UpdateSubresource`.
  `debug_read_texture` is a test hook that reads level 0 back through a staging copy; the RHI route
  (`copy_target_to_buffer`) replaces it in slice 2.
- **The command list executes at record time.** D3D11's immediate context has no separate recording
  object, so each call runs in order and the GPU runs it asynchronously. `submit_async` flushes and arms
  an event query, `is_complete` polls it, `submit` waits. `copy_target_to_buffer` maps a staging
  copy, so it blocks: a test and tooling path.
- **One immediate context under a mutex.** The RHI contract is single-threaded per device; the lock
  covers resource destructors that run elsewhere.

## Testing

Three ctest entries run on a hardware or WARP device: `d3d11_backend` (device, buffers, textures,
targets, copies), `d3d11_draw` (the batched 2D pipeline; skips without DXBC) and
`gpu_conformance_d3d11` (the shared suite, 12 checks, timestamps skipped), plus `d3d11_swapchain` on a
real window. Each has a `_warp` twin that sets `TESSERA_D3D11_ADAPTER=warp`, so the software
old-device path runs on any Windows machine; a number in that variable picks a DXGI adapter.


`tests/gpu/rhi/d3d11_backend_tests.cpp` (ctest `d3d11_backend`): device and capability flags,
buffer ranges and bounds, texture write and region round trips (including a padded source pitch),
R8 textures, refusals. It skips with a message when no feature level 11_0 device exists.

## Shaders (slice 3)

`tessera_embed_dxbc` in the backend's CMake takes each program's portable SPIR-V from the shared
cross step, runs `spirv-cross --hlsl --shader-model 50`, compiles it with `fxc` (Windows SDK) and
embeds the DXBC (`TESSERA_D3D11_FXC` overrides the path). Without `TESSERA_SHADER_CROSS` the
backend still builds; `d3d11_shader_ids()` is empty and `create_pipeline` throws naming the id. The
portable interface maps to registers: push constants `b0`, record buffer `t0`, sampled image `t1`,
sampler `s2`. RHI slot 0 is the sampled image and slot 1 the storage set.

## Parity

The `d3d11` arm joins `gpu_backend_parity` with the `d3d11_vs_lavapipe` pair (the D3D12 tolerances).
On the RTX 4060 against the committed lavapipe references, seven of eight scenes match; `alpha_blend`
differs by the same 1541 pixels as native Vulkan on that GPU, so it is a hardware-vs-lavapipe
difference, not a D3D11 one.

## App window driver

`TESSERA_BUILD_D3D11=ON` links the backend into `tessera_app_window` and defines
`TESSERA_HAS_D3D11`; a group selects it with `WindowDeviceOptions::backend = rhi::Backend::D3D11`
(guibench: `--d3d11`; its `--capture` path is an offscreen Vulkan render and ignores the flag). Two
app-side fixes came with it: the window's batched2d pipeline asks for the second sampled set only
when `supports_second_sampled_target()` (that set only keeps layouts compatible with the
blend-composite pipeline, which a device without it never creates), and the swapchain resizes in
place like D3D12. A pipeline layout may declare the storage set even when its program (glass_blur)
never reads it. This also lets the app run on D3D12, whose pipeline refused the declaration.

## Slice 5b notes

- **Blit.** D3D11 has no stretching copy, so `blit_target` draws a fullscreen triangle that samples the
  source (`shaders/blit.hlsl`, HLSL straight to DXBC, private to this backend). It replaces all bound
  state, and the list forgets its pipeline so the caller rebinds, as after any pass.
- **LCD text.** `batched2d_lcd.frag` has no portable branch (WGSL has no output index), so its
  image and sampler registers are remapped to t1/s2 after SPIRV-Cross (`cmake/remap_lcd_registers.cmake`).
  The blend is `SRC1_COLOR` / `INV_SRC1_COLOR`; the alpha channel uses `SRC1_ALPHA` because D3D11
  forbids colour factors there, and that is the value Vulkan's colour factor reads for alpha anyway.
  `supports_dual_source_blend()` follows the program being in the table.
- **Timestamps.** The capability is a one-time probe of a disjoint query; a list that is armed with
  `begin_gpu_timestamps` owns its three queries.
- **Memory.** Live and peak bytes per `MemoryCategory`, plus DXGI local and non-local budgets.

## Deliberately not implemented

- **Device recovery.** `status()` reports `Lost` after `DXGI_ERROR_DEVICE_REMOVED`/`RESET`, found on
  present and submit; `recover()` keeps the RHI default `NotSupported`, which the contract prescribes
  for every non-Vulkan backend. The host recreates the device and its resources.
- **Per-pixel-alpha windows.** They need a DirectComposition swapchain; `alpha_mode()` stays Opaque.
  Wanting it is the signal to move that machine to D3D12, which supports it.
- **Depth, 3D and compute** are out of scope by ADR-150.
