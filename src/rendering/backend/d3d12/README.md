# Direct3D 12 backend

Tier 3 ([ADR-084](../../../../decisions/ADR-084-native-d3d12-backend.md)). Implements RHI 1.26 on
Windows. Design: [d3d12-backend.md](../../../../docs/design/gpu/d3d12-backend.md).

Build: `-DTESSERA_BUILD_D3D12=ON -DTESSERA_SHADER_CROSS=ON`; run a window with the D3D12 backend by
setting `WindowDeviceOptions::backend` (guibench: `--d3d12`).

Known gaps: no filtered blit (`supports_scaled_present` false), no mipmaps, no texture arrays, no
compute, no dual-source blend, no analytic gradients, opaque swapchain only. External texture import
(RHI 1.35, #1302) opens shared NT handles and imports the shared fence, but NV12 sampling waits on the
Y/UV conversion pipeline (`nv12_sampling` is false); WARP reports no external texture support. Not in
CI.

Tests: `ctest -R "d3d12_backend|gpu_conformance_d3d12"`; run GPU tests one at a time, and try
`TESSERA_D3D12_ADAPTER=warp` first.
