# ADR-084: Windows gets a native Direct3D 12 backend (Tier 3 first)

- Status: Implemented
- Date: 2026-12-03
- Area: rendering
- Issues: none
- Evidence: [d3d12_device.cpp](../src/rendering/backend/d3d12/src/d3d12_device.cpp) and [d3d12-backend.md](../docs/design/gpu/d3d12-backend.md) implement the opt-in Tier 3 Direct3D 12 backend.
- Related: [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) (thin RHI),
  [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning, shader chain, tiers),
  [ADR-053](ADR-053-native-metal-backend.md) (the same recipe for Metal)
- History: Accepted (2026-12-03, owner: "thử triển khai DirectX backend, chọn D3D12 trước")

## Context

Windows runs Vulkan only. Some Windows drivers ship weak or broken Vulkan swapchains (resize shows
black bands, missing present modes), while their Direct3D 12 path is the one the vendor tests.
ADR-049 made a new backend cheap: a versioned RHI, a `shader_id` registry and a GLSL to SPIR-V to
HLSL to DXIL build path.

## Decision

1. Add `src/rendering/backend/d3d12` (RHI 1.26, `Backend::D3D12`), Windows only, behind
   `TESSERA_BUILD_D3D12` (OFF by default, in no preset). It needs `TESSERA_SHADER_CROSS=ON`.
2. It enters at **Tier 3** ([writing-a-backend.md](../docs/guides/writing-a-backend.md)): it is
   not in CI. Promotion needs a WARP (software D3D12) lane and a named maintainer.
3. Shaders are the existing GLSL sources, cross-compiled to SM 6.0 DXIL with the Windows SDK `dxc`
   (the Vulkan SDK's `dxc` is unsigned and D3D12 rejects it).
4. Windows picks the backend per window with `WindowDeviceOptions::backend`; Vulkan stays the default.
5. Known gaps are capabilities, not hidden: no filtered blit (`supports_scaled_present` false), no
   mipmaps, no texture arrays, no compute, no dual-source blend, no analytic gradients, opaque
   swapchain only.

## Consequences

- Conformance (`gpu_conformance_d3d12`), a D3D12 unit suite (`d3d12_backend`) and an 8-scene parity
  run against lavapipe/Vulkan exist and run locally on Windows.
- Root descriptors have no bounds checking: an undersized clip buffer page-faults the GPU. Callers
  size it with `gpu::clip::buffer_bytes`.
- Debug aids: `TESSERA_D3D12_ADAPTER`, `TESSERA_D3D12_VERBOSE`, `TESSERA_D3D12_VALIDATION`.
