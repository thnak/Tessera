# External texture import

Status: RHI 1.35 seam implemented (issue #1302, V1-M3). The null backend and the capability/refusal
paths are tested on every host; the Windows Vulkan/D3D12 interop compiles there and is the follow-up
to runtime-verify; the NV12 sampler path remains (section 7).

Companion to [`rhi.md`](rhi.md) section 5.8, which states the contract. This note explains the
design and records what is deliberately absent.

## 1. Why

A platform video decoder, a camera and some native surfaces already own a GPU texture. Copying it to
the CPU and back to Tessera's device costs the frame twice ([`compute-dataflow.md`](../compute-dataflow.md)
section 5.2: a 1080p RGBA frame is 8.3 MB, so 30 fps of upload is about 250 MB/s on the UI thread).
The import lets Tessera's draws sample the producer's texture directly.

The consumer is a `VideoSurface` ([`media-components-v1.md`](../../specs/media-components-v1.md)),
camera preview ([`media-capture-v1.md`](../../specs/media-capture-v1.md)) and the X11 special-surface
fallback of [`frame-graph.md`](frame-graph.md) section 3. The producer in the first slice is the
Media Foundation decoder of issue #1303.

Relationship to [ADR-137](../../../decisions/ADR-137-gpu-external-memory-interop.md): that ADR
decides the **export** direction (Tessera allocates memory a vendor compute stage imports) and
states the rule this seam follows - an OS handle crosses the RHI as an opaque integer plus a kind
tag, never a vendor type, and the crossing is capability-gated. Issue #1302's owner decision
(2026-12-04) separately decides the **import** direction (Tessera consumes a producer's handle) for
this slice. The two directions share the handle shape and the capability discipline; they are not the
same surface and neither ADR gates the other.

## 2. The seam

`include/tessera/rendering/rhi/external_texture.hpp` holds the types; `device.hpp` adds three
defaulted virtuals:

```cpp
Device::external_texture_caps() -> ExternalTextureCaps
Device::import_external_texture(const ExternalTextureDesc&)
    -> std::expected<std::unique_ptr<ExternalTexture>, ExternalTextureError>
CommandList::bind_external_texture(slot, const ExternalTexture&)
```

- `ExternalTextureDesc` carries the producer's shared NT handle (`std::uint64_t` plus
  `ExternalHandleType`), the optional shared timeline fence, the luma extent, the format and the
  YUV color info. `ExternalTextureUsage` names the only supported use (`Sampled`); `RenderTarget`
  exists so a caller that asks for it is refused loudly instead of silently sampled.
- `ExternalTextureCaps` names the handle families, formats, NV12 import and NV12 **sampling**, and
  whether the shared-fence handshake works. It is the only authority; a caller never infers a
  capability from the backend name.
- `ExternalTexture` is a distinct type, not a `Texture` and not a `RenderTarget`. That is the
  structural half of "sampled only": there is no upload call, no render-pass call and no
  `bind_sampled_target` that can name it. `valid_external_texture_desc` is the shared shape check
  every backend runs before device support: a named handle type, a non-zero handle and extent, a
  fence handle exactly when a fence type is named, and an even NV12 extent.

Error order is the contract's: `InvalidArgument` (malformed), `SampledOnly` (`usage ==
RenderTarget`), `Unsupported` (the capability says no), `DeviceLost`, `Backend` (the platform API
rejected the handle). There is **no fallback copy**: the issue's acceptance rule and ADR-137's
capability rule both forbid an import that quietly degrades. The caller keeps its CPU path.

## 3. Capability matrix

| Backend | Capability | Notes |
|---|---|---|
| Vulkan, Windows | `d3d11_texture`, `bgra8`, `rgba8`, NV12 import when `VK_KHR_external_memory_win32` is enabled; `fence_sync` too when `VK_KHR_external_semaphore_win32` is | The extensions are enabled at device creation only when the driver advertises them; a device without them answers empty. Sections 4-5. |
| Vulkan, other hosts | empty | The Win32 handle types do not exist off Windows; the RHI must not fake them. |
| D3D12 | all handle families and formats, `fence_sync`; `nv12_sampling` false | Sections 4-5. A WARP adapter reports empty (the issue's WARP acceptance). |
| WebGPU | empty | `importExternalTexture` takes an `HTMLVideoElement`/`VideoFrame`, not an opaque native handle. The answer lives in the host-tested `webgpu::external_texture_import_caps()`. |
| Metal, D3D11 | empty | `CVMetalTextureCache` and a D3D11 import are their own follow-ups; the defaults are the honest answer. |
| null | all-true behind `create_null_external_texture_device` | Records import/acquire/release/bind and counts the refusals; the default null device reports empty and counts an unsupported import. |

`sandbox`/no-extension runs are therefore the same code path as a supported device's refusal: empty
caps, `Unsupported`, no crash.

## 4. Synchronization

The producer writes a frame, signals a timeline fence value, and Tessera samples only after that
value. The renderer then signals the next value for the producer to reuse the texture.

- `ExternalTexture::acquire(producer_value)` records a GPU wait on the next submission that samples
  the texture. It never blocks the CPU (ADR-021).
- `ExternalTexture::release()` records the renderer's signal and returns the value the producer waits
  on (the acquired value plus one). It returns 0 when the import named no fence; the caller then
  synchronizes CPU-side.
- An import naming no fence is legal: `fence_sync` says whether a shared fence can be imported at
  all, and `acquire`/`release` become no-ops.
- The edge is one frame: acquire queues a wait, release queues a signal, and the next command-list
  submission consumes both and clears them. A backend bounds the number of edges per frame and
  throws rather than dropping one.

D3D12 uses `ID3D12CommandQueue::Wait`/`Signal` on the imported `ID3D12Fence` - a queue-side wait, not
a CPU wait. Vulkan imports the fence as a `VK_SEMAPHORE_TYPE_TIMELINE` semaphore
(`VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT`) and adds its value to the submission's wait
and signal arrays next to the swapchain's acquire/present edges.

## 5. Backend notes

**Vulkan, Windows.** The image is created over the NT handle:
`VkExternalMemoryImageCreateInfo` with `VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT`, optimal
tiling, sampled usage, then `vkGetMemoryWin32HandlePropertiesKHR` picks a memory type compatible with
`vkGetImageMemoryRequirements`, a dedicated `VkImportMemoryWin32HandleInfoKHR` allocation binds it.
BGRA8/RGBA8 get one color view and the device's sampled-image descriptor set; NV12 gets an R8 plane-0
view and an R8G8 plane-1 view of `VK_FORMAT_G8_B8R8_2PLANE_420_UNORM` (section 7). The first
`bind_external_texture` records the `UNDEFINED -> SHADER_READ_ONLY_OPTIMAL` transition outside the
render pass, in the same submission as the acquire wait. The extension names are enabled only when
advertised, so capability reporting is the same fact the device was created with.

**D3D12.** `ID3D12Device::OpenSharedHandle` opens the texture and the optional fence; a single-plane
format gets one SRV, NV12 gets an `R8_UNORM` plane-0 SRV and an `R8G8_UNORM` plane-1 SRV
(`PlaneSlice`). `bind_external_texture` copies the single-plane SRV into the shader-visible ring,
like `bind_texture`, with the video sampler (linear, clamp-to-edge). WARP reports empty.

**Null.** `create_null_external_texture_device` reports the full set; a valid import returns a
`NullExternalTexture` whose `acquire`/`release` record the values, and a command list records
`bind_external_texture` in command order. A default null device reports empty, counts the unsupported
import, and its list refuses the bind with the missing capability. The sampled-only refusal is
counted when a descriptor asks for `RenderTarget`.

## 6. Lifetime and device loss

The import owns the API object, not the producer's memory: the producer keeps its handle reference
alive for the import's lifetime, and both follow `resource-lifecycle-v1.md`. Handles are
epoch-scoped. On device loss the import is invalid with every other caller-owned RHI object; the
caller destroys it and, after `recover()`, imports again. A real device loss abandons the handles
with the device; a simulated loss destroys them so validation stays clean. The video surface shows
its poster while it has no import, per `media-components-v1.md` section 2. The external texture counts
as a live resource, so `recover()` reports `ResourcesOutstanding` until it is destroyed (the same
rule as a texture or target).

## 7. NV12 sampling: precisely what remains

The import, plane views, capability bit (`nv12`) and refusal are in place. What is not is the
sampler path that turns two planes into RGB in the batched2D draw. It is a contained but real
pipeline addition, not a one-line branch:

1. A fragment variant (Vulkan and D3D12) that declares the R8 Y sampler and the R8G8 UV sampler at
   two bindings, and the push-constant block carrying the BT.601/709/2020 matrix and limited/full
   range (the descriptor already carries `YuvColorInfo`).
2. A pipeline layout with those two samplers; `ExternalTextureCaps::nv12_sampling` stays false until
   it exists, so a caller never binds one that would throw at draw time.
3. `bind_external_texture` accepting the two-plane case, and the batched2D renderer choosing the
   variant for an external quad (it currently batches one sampled image per draw).
4. The conformance cases on both backends: a BGRA import and an NV12 import from a D3D11 producer,
   drawn and read back within a tolerance of a CPU conversion for BT.601/709 and both ranges, plus
   the frame-N+1/frame-N fence test on D3D11/D3D12 where a producer exists.

The RHI surface does not change for that work: it is a shader/pipeline and renderer slice.

## 8. Tests

- `rhi_null` pins RHI 1.35.
- `rhi_external_texture_null` covers the descriptor shape matrix, capability honesty (empty device
  refused and counted, opt-in device full), the sampled-only refusal, the acquire/release values and
  the recorded bind (BGRA and NV12).
- `external_texture_backend` creates a real Vulkan device, asserts the empty capability set and a
  clean `Unsupported` import on a non-Windows host, and accepts the Windows lane's reported answer
  with a fake handle refused as `Backend`.
- `webgpu_mapping` pins the host-built WebGPU answer (empty).

The Windows interop itself is compiled by the Windows lane but not runtime-verified on this host;
that verification, the D3D11 producer and the NV12 conformance cases are the follow-up slice with
issue #1303.
