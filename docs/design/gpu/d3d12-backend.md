# Direct3D 12 backend

Decision: [ADR-084](../../../decisions/ADR-084-native-d3d12-backend.md). Code:
`src/rendering/backend/d3d12/`. RHI version 1.26.

## Shaders

GLSL to portable SPIR-V, SPIRV-Cross to HLSL (SM 6.0, `--flip-vert-y`), signed DXIL from the Windows
SDK `dxc`, embedded as byte arrays and looked up by `shader_id` in `d3d12_shader_registry`.

## Binding model

One root signature per pipeline shape, in this order: 32-bit constants (push constants, b0), an SRV
table (t1), a sampler table (s2), a root SRV for the storage buffer (t0 space1). Four prebuilt
samplers (filter by address mode) live in a shader-visible sampler heap. SRVs are copied into a
shader-visible ring heap (8192 descriptors) whose reuse is guarded by the queue fence.

## Resources and lifetime

Buffers live on UPLOAD/READBACK heaps, persistently mapped. A render target rests in
PIXEL_SHADER_RESOURCE | COPY_SOURCE; MSAA targets keep a multisample resource and resolve at
`end_render_pass`. Release is deferred through `D3d12Device::retire()`, keyed on the last submitted
fence value. Readback repacks rows through an aligned scratch buffer when the row pitch is not a
multiple of 256.

## Presentation

DXGI flip model (`FLIP_DISCARD`, UNORM formats), `DXGI_SCALING_STRETCH`, a frame-latency waitable
object, tearing when vsync is off and the platform allows it. `resize()` records a pending extent;
the next `acquire_next_image` drains the queue, calls `ResizeBuffers` and returns `OutOfDate`.
Resize costs about 5 ms; the stretched previous frame is shown until the next present.

## Debugging

`TESSERA_D3D12_ADAPTER` (index or `warp`), `TESSERA_D3D12_VERBOSE` (adapter list, removal reason,
resize/acquire/present timing), `TESSERA_D3D12_VALIDATION` (`1` debug layer, `gpu` adds GPU-based
validation; messages go to stderr). GPU-based validation on WARP is the way to find out-of-bounds
root-descriptor reads, which crash real drivers.
