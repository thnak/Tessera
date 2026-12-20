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
| 2 | Render targets, command list, copy to buffer, readback; HLSL via the SPIR-V cross-compile path | next |
| 3 | `batched2d` pipeline, push constants as a constant buffer, blending (incl. dual-source), conformance suite | planned |
| 4 | Swapchain (flip model where available), resize, damage present | planned |
| 5 | Mip chains, 4x MSAA, storage buffers via SRV; pipeline cache identity | planned |

Compute and the draw-3D seam are not planned (ADR-150 item 4).

## Slice 1 decisions

- **Buffers are STAGING.** The RHI `Buffer` is CPU readable and writable; nothing binds it yet, so
  one host-visible kind serves every usage. Slice 2 adds a GPU-side twin for vertex, index, uniform
  and storage buffers.
- **Textures are DEFAULT usage with a shader-resource bind**, updated with `UpdateSubresource`.
  `debug_read_texture` is a test hook that reads level 0 back through a staging copy; the RHI route
  (`copy_target_to_buffer`) replaces it in slice 2.
- **One immediate context under a mutex.** The RHI contract is single-threaded per device; the lock
  covers resource destructors that run elsewhere.

## Testing

`tests/gpu/rhi/d3d11_backend_tests.cpp` (ctest `d3d11_backend`): device and capability flags,
buffer ranges and bounds, texture write and region round trips (including a padded source pitch),
R8 textures, refusals. It skips with a message when no feature level 11_0 device exists.
