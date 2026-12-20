# ADR-150: Old-device fallback: no Direct3D 11 backend yet, software fallback first

- Status: Proposed
- Date: 2026-12-20
- Area: rendering
- Issues: none
- Evidence: The RHI `Backend` enum is Null, Vulkan, WebGpu, Metal, D3D12 ([types.hpp](../include/tessera/rendering/rhi/types.hpp)). The Vulkan backend requests `VK_API_VERSION_1_3` and rejects devices below it (`src/rendering/backend/vulkan/src/vulkan_instance.cpp`). Qt Quick and gpui-kit default to Direct3D 11 on Windows ([benchmark-vs-qt.md](../docs/design/benchmark-vs-qt.md)), so D3D11 is the incumbent comparison, not a Tessera path. No measurement of the share of target machines that lack Vulkan 1.3 and D3D12 exists yet; the trigger below is how that evidence gets gathered.
- Related: [ADR-001](ADR-001-vulkan-1-3-baseline.md) (Vulkan 1.3 baseline), [ADR-003](ADR-003-thin-rhi-and-batched-2d-renderer.md) (thin RHI), [ADR-009](ADR-009-deterministic-headless-golden-tests.md) (goldens), [ADR-011](ADR-011-shader-authoring-and-cross-compilation.md) (shader authoring), [ADR-049](ADR-049-backend-extensibility.md) (backend tiers and conformance), [backends.md](../docs/design/gpu/backends.md).
- Terms: **old device** = a machine whose GPU or driver offers neither Vulkan 1.3 nor Direct3D 12 feature level 11_0 or higher. **Software fallback** = a CPU rasterizer behind an existing backend (WARP behind D3D12, Mesa lavapipe behind Vulkan).

## Context

The supported backends need Vulkan 1.3 or Direct3D 12 (Windows 10+), Metal, or WebGPU. A machine with a pre-2012 GPU, an old driver, or Windows 7/8 has none of them. Direct3D 11 is the one API those machines do run, which is why it keeps coming up.

A D3D11 backend is not a port of the D3D12 one. It has no explicit barriers, no pipeline state objects, no command-list recording model that matches `rhi::CommandList`, and its compute and atomic-buffer support depends on the feature level. The RHI features that would each need a fallback are storage buffers (ADR-068), analytic gradients (RHI 1.20), compute (RHI 1.22), the draw-3D seam (RHI 1.28), and the dual-source blend and buffer-to-texture copy capabilities. ADR-049 requires every backend to pass the shared conformance suite and, for pixel goldens, to agree with the lavapipe reference.

## Decision

1. **No Direct3D 11 backend is built for V1.** The backend set stays as in ADR-049.
2. **Old devices fall back to software, through backends that already exist.** On Windows the D3D12 backend selects WARP when no hardware adapter meets feature level 11_0; on Linux the Vulkan backend already runs on lavapipe. Both are slow but correct, and both keep the one-renderer guarantee (same shaders, same goldens). The app reports which adapter it picked through the existing device info so a slow lane is explainable.
3. **A D3D11 backend is reconsidered only when a trigger fires:** a named customer or measurement shows a meaningful share of target machines that have D3D11 hardware but fail both Vulkan 1.3 and D3D12 *and* where WARP cannot hold the frame budget on the V1 sample apps.
4. **If it is built, it is a reduced-feature Tier 2 backend (ADR-049 tiering), not a full one.** It targets feature level 11_0, reports the missing RHI capabilities as unsupported through the existing `supports_*` queries so the renderer takes its fallback paths, uses HLSL cross-compiled from the shared GLSL through `tessera_cross_compile_shader` (ADR-049 item 3), and must pass the conformance suite for the capabilities it reports. It does not get compute or draw-3D.

## Consequences

- No new backend to test, golden and maintain; old devices get a slow but identical result.
- Windows 7/8 stays unsupported. WARP needs the D3D12 runtime, so it does not help there; this is accepted.
- The trigger gives an explicit place to record evidence instead of reopening the question each time.
- Software frame times on large windows may miss the budget; the diagnostics already expose adapter and frame time, so this is observable.

## Alternatives considered

- **Build a full D3D11 backend now:** broadest device reach, but it duplicates the backend work ADR-001 rejected for D3D12/Metal in V1 and cannot express half the RHI.
- **Build a reduced D3D11 backend now:** cheaper, but without data on how many machines need it, it is maintenance for an unmeasured audience. Kept as the plan in item 4 if the trigger fires.
- **Use ANGLE or wgpu to reach D3D11:** a large third-party dependency (new entries in `docs/specs/dependencies.md` and `THIRD_PARTY_NOTICES.md`) and a second abstraction under our RHI, against ADR-003's thin-RHI rule.
