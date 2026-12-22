# External texture import

Status: implemented (RHI 1.35 seam, RHI 1.37 NV12 sampling and list use, RHI 1.38 colour description;
issues #1302 and #1902, V1-M3). The Windows Vulkan and D3D12 interop is runtime-verified with a D3D11 producer (section 8). The `surface` of a `Video` is the caller
([`media-engine/runtime.md`](../media-engine/runtime.md)) and Media Foundation feeds it
([`media-engine/windows.md`](../media-engine/windows.md)).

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

`include/tessera/rendering/rhi/external_texture.hpp` holds the types; `device.hpp` adds four
defaulted virtuals:

```cpp
Device::external_texture_caps() -> ExternalTextureCaps
Device::import_external_texture(const ExternalTextureDesc&)
    -> std::expected<std::unique_ptr<ExternalTexture>, ExternalTextureError>
CommandList::use_external_texture(const ExternalTexture&)
CommandList::bind_external_texture(slot, const ExternalTexture&)
```

- `ExternalTextureDesc` carries the producer's shared NT handle (`std::uint64_t` plus
  `ExternalHandleType`), the optional shared timeline fence, the luma extent, the format and the
  YUV color info (matrix, range, primaries, transfer and chroma siting; section 7.1).
  `ExternalTextureUsage` names the only supported use (`Sampled`); `RenderTarget`
  exists so a caller that asks for it is refused loudly instead of silently sampled.
- `ExternalTextureCaps` names the handle families, formats, NV12 import and NV12 **sampling**, and
  whether the shared-fence handshake works. It is the only authority; a caller never infers a
  capability from the backend name.
- `ExternalTexture` is a distinct type, not a `Texture` and not a `RenderTarget`. That is the
  structural half of "sampled only": there is no upload call, no render-pass call and no
  `bind_sampled_target` that can name it. `valid_external_texture_desc` is the shared shape check
  every backend runs before device support: a named handle type, a non-zero handle and extent, a
  fence handle exactly when a fence type is named, and an even NV12 extent.

- `use_external_texture` declares that the list samples the texture and so carries its fence edges;
  a bind implies it. A list holds at most `kMaxExternalTexturesPerList` (16) and throws beyond.
- `bind_external_texture` is legal inside a render pass. An NV12 texture and a pipeline created with
  `PipelineDesc::nv12_sampled` need each other; any other pairing is a `std::logic_error`.

Error order is the contract's: `InvalidArgument` (malformed), `SampledOnly` (`usage ==
RenderTarget`), `Unsupported` (the capability says no), `DeviceLost`, `Backend` (the platform API
rejected the handle). There is **no fallback copy**: the issue's acceptance rule and ADR-137's
capability rule both forbid an import that quietly degrades. The caller keeps its CPU path.

## 3. Capability matrix

| Backend | Capability | Notes |
|---|---|---|
| Vulkan, Windows | `d3d11_texture` with each format the driver says it can import; `nv12_sampling` when NV12 imports and the second sampled set exists; `fence_sync` with `VK_KHR_external_semaphore_win32` | Each format is asked through `vkGetPhysicalDeviceImageFormatProperties2` with the handle type, not assumed from the extension. Sections 4-5. |
| Vulkan, other hosts | empty | The Win32 handle types do not exist off Windows; the RHI must not fake them. |
| D3D12 | all handle families and formats, `fence_sync`; `nv12_sampling` when the `batched2d_nv12` DXIL is in the build | Sections 4-5. The software adapter (WARP) reports empty, the issue's acceptance rule. |
| WebGPU | empty | `importExternalTexture` takes an `HTMLVideoElement`/`VideoFrame`, not an opaque native handle. The answer lives in the host-tested `webgpu::external_texture_import_caps()`. |
| Metal, D3D11 | empty | `CVMetalTextureCache` and a D3D11 import are their own follow-ups; the defaults are the honest answer. |
| null | all-true behind `create_null_external_texture_device` | Records import/acquire/release/bind and counts the refusals; the default null device reports empty and counts an unsupported import. |

`adapter_luid` names the device's DXGI adapter. A shared handle opens only on the adapter that made
it, so a producer creates its D3D11 device there; on a two-GPU machine the default adapter can differ.

`sandbox`/no-extension runs are therefore the same code path as a supported device's refusal: empty
caps, `Unsupported`, no crash.

## 4. Synchronization

The producer writes a frame, signals a timeline fence value, and Tessera samples only after that
value. The renderer then signals the next value for the producer to reuse the texture.

- `ExternalTexture::acquire(producer_value)` queues a GPU wait on the texture. It never blocks the
  CPU (ADR-021).
- `ExternalTexture::release()` queues the renderer's signal and returns the value the producer waits
  on (the acquired value plus one). It returns 0 when the import named no fence, or without an
  acquire; the caller then synchronizes CPU-side.
- The edges belong to the texture. The next submitted list that **uses** it carries them, once: the
  wait before the list's commands, the signal after them. A list that does not use the texture never
  consumes them, so a second window's frame cannot release a picture early.
- An edge no list carries is never signalled, and the producer then waits forever. Call the pair only
  for a frame whose list uses the texture (`Batched2DRenderer::push_external_texture` answers that).
- **The producer queues the signal for N before the renderer submits.** D3D11 refuses
  `Signal(N)` with `E_INVALIDARG` while a Vulkan submission holding the N+1 release is queued
  (observed on the AMD driver; D3D12 accepted it). A decoder does this naturally: write, signal,
  flush, then publish the frame. Publishing before the GPU has finished the write is fine.
- A picture shown for several frames repeats the pair with the last released value. So does each quad
  when one list shows it several times; `ExternalFenceEdges` merges those pairs into one wait for the
  first value and one signal of the last, or the list would wait for a value only it signals.
- An import naming no fence is legal: `fence_sync` says whether a shared fence can be imported at
  all, and `acquire`/`release` become no-ops.

D3D12 uses `ID3D12CommandQueue::Wait`/`Signal` on the imported `ID3D12Fence` - a queue-side wait, not
a CPU wait. Vulkan imports the fence as a `VK_SEMAPHORE_TYPE_TIMELINE` semaphore
(`VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT`) and adds its value to the submission's wait
and signal arrays next to the swapchain's acquire/present edges.

## 5. Backend notes

**Vulkan, Windows.** The image is created over the NT handle:
`VkExternalMemoryImageCreateInfo` with `VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT`, optimal
tiling, sampled usage, then `vkGetMemoryWin32HandlePropertiesKHR` picks a memory type compatible with
`vkGetImageMemoryRequirements`, a dedicated `VkImportMemoryWin32HandleInfoKHR` allocation binds it.
BGRA8/RGBA8 get one color view and the device's sampled-image descriptor set. An NV12 image is
`VK_FORMAT_G8_B8R8_2PLANE_420_UNORM` with `VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT`, an R8 plane-0 view at
set 0 and an R8G8 plane-1 view at set 2 (the second sampled set of RHI 1.27).

Between submissions the image belongs to `VK_QUEUE_FAMILY_EXTERNAL` in `GENERAL` layout. A list that
uses it is submitted behind a one-off **prologue command buffer** with the acquire barrier, and records
the release barrier at its end. The prologue is what makes a bind inside a render pass legal: the
barrier need not be in the list. The API objects sit behind a shared pointer the list keeps until its
fence completes, so the import may be destroyed as soon as its last list is submitted.

**D3D12.** `ID3D12Device::OpenSharedHandle` opens the texture and the optional fence; a single-plane
format gets one SRV, NV12 gets an `R8_UNORM` plane-0 SRV and an `R8G8_UNORM` plane-1 SRV
(`PlaneSlice`). `bind_external_texture` copies the SRVs into the shader-visible ring, like `bind_texture`, with the
video sampler (linear, clamp-to-edge); chroma has its own root table (t3). The queue `Wait` goes before
and the `Signal` after `ExecuteCommandLists`. Destruction retires the resource behind the device's
frame fence.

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

## 7. NV12 sampling and the renderer

`Batched2DRenderer::push_external_texture(rect, texture, uv, color, turn)` draws the texture with the clip,
transform, opacity and blend rules of every other quad. It returns false, and records nothing, when
the quad is culled, no frame is open, or the texture is NV12 and no NV12 pipeline is set; a caller
queues the fence pair only on true. Each external quad is its own batch, because it takes the texture
slot (and, for NV12, the pipeline and push constants).

- **Program.** `batched2d_nv12` is `batched2d.frag` compiled with `TESSERA_NV12`, so clips and
  antialiasing cannot drift. It samples luma and chroma, applies the conversion and multiplies by the
  vertex color.
- **Conversion.** `gpu::yuv_to_rgb(YuvColorInfo)` (`yuv_conversion.hpp`) derives the coefficients of
  BT.601, BT.709 or BT.2020 with limited or full range from Kr/Kb. They travel in the push constants
  with the `uv` bounds, the chroma offset and the transfer; the 96-byte block fits the shared
  112-byte range, and no other program reads or pays for it.
- **Crop.** A decoder's coded size is often larger than the picture (1088 rows for 1080). Pass the
  visible part as `uv`: each plane is clamped half a texel of its own inside, so linear filtering
  never pulls the padding in.
- **Pipeline.** `vulkan::batched2d_nv12_pipeline_desc()` serves both backends (D3D12 resolves the
  shader id). In a window, `WindowHost::video_device()` hands out the device for importing pictures and
  creates the pipeline (`WindowDevice::ensure_nv12_pipeline()`). `WindowMedia` asks it every tick, so
  the pipeline exists before the first picture and again after a device loss.
- **Frame graph.** An import is an `ExternalTexture` resource: `FrameGraphResourceBinding::external`
  binds it, a pass declares a `ShaderRead`, and the executor's transition calls `use_external_texture`
  on the list. No other state is accepted, so a graph cannot write one.

Limit, on purpose: 4x MSAA works through the pipeline's sample count but has no interop test.

### 7.1 Colour (RHI 1.38, issue #1902)

The target is SDR sRGB. The shader reads `YuvColorInfo` from the import, so a stream whose colour
description changes needs a new import. BT.601 and BT.709 SDR signals are shown unconverted, as before.

- **Chroma siting.** The chroma coordinate moves by a quarter chroma texel on each co-sited axis:
  `Left` horizontally, `TopLeft` on both, `Center` not at all. The default is `Left`, what MPEG-2,
  H.264 and H.265 mean when they give no location. BT.2020 and BT.2100 4:2:0 is top-left; the
  descriptor does not guess that from the matrix, the producer says it.
- **Primaries.** `Unspecified` means BT.2020 with the BT.2020 matrix or an HDR transfer, else BT.709.
  BT.2020 light is multiplied by the BT.2020-to-BT.709 matrix and hard-clipped
  (Rep. ITU-R BT.2407 section 2): colours inside BT.709 are exact, more saturated ones clip and can
  shift in hue. SDR signals are linearised and re-encoded with the sRGB curve (IEC 61966-2-1), the one
  the target is shown with, so greys keep their code.
- **PQ** (SMPTE ST 2084) is decoded to absolute light. **HLG** (ARIB STD-B67) is decoded with its
  inverse OETF and the OOTF of a 1000 cd/m2 display, system gamma 1.2. Both as in Rec. ITU-R BT.2100-3.
- **Tone mapping.** The EETF of Rep. ITU-R BT.2408-8 annex 5 (also in BT.2390-8), applied to
  max(R, G, B) so hue stays. It maps an assumed 1000 cd/m2 mastering peak to 203 cd/m2, the BT.2408
  HDR reference white, which is SDR white here. Below about 88 cd/m2 it is the identity. It runs
  before the gamut matrix.

Limits, on purpose: the mastering peak is a constant (no MaxCLL or ST 2086 field), so PQ highlights
above 1000 cd/m2 clip to white; the only HDR format is 8-bit NV12, because P010 is not importable; and
BT.601-era primaries (SMPTE 170M, EBU) are shown as BT.709. HDR output is out of scope.

## 8. Tests

- `rhi_null` pins the RHI version; `webgpu_mapping` pins the empty WebGPU answer.
- `rhi_external_texture_null` covers the descriptor shape matrix, capability honesty, the sampled-only
  refusal, the acquire/release values and the bind rules.
- `batched2d_external_null` covers the renderer's refusals, batching and rebinding, damage, and the
  frame-graph read.
- `external_fence_edges` covers the merged fence pairs; `media_surface_renderer` draws a `Video`
  surface through the real sink and renderer.
- `yuv_conversion` checks the coefficients against an independent CPU conversion, the colour block the
  shader receives, and the HDR reference (`color_reference.hpp`) against published values.
- `nv12_shader_gpu` runs the shader on any Vulkan device, lavapipe included, with two render targets as
  the planes: every matrix, range, siting, gamut and transfer over the whole picture, and the crop clamp.
  Between two chroma values the reference allows the sampler one code of rounding, which lavapipe uses.
- `external_texture_backend` checks a real device's capability answer and a refused fake handle.
- `external_interop` (Windows) runs a D3D11 producer against Vulkan and D3D12: BGRA and NV12 for every
  colour description of `nv12_shader_gpu`, the crop, the paint sink with one picture twice in a list, and the fence in both directions with the producer's queue held. It
  fails on any Vulkan validation message. Its optional argument is a device index.
- `window_video` (Windows, Vulkan with test hooks) draws a producer's NV12 picture in a hidden window,
  before and after an injected device loss.

Verified on 2026-12-22, with at most one step of channel difference to the CPU conversion: Vulkan and
D3D12 on an AMD Radeon RX 5300M and on the AMD integrated GPU. (WARP opened the same handles and
passed before it was made to report empty when chosen by index too.) **Not verified:**
Intel and NVIDIA drivers and an `ID3D12Resource` handle. `media_window` checks a decoder's pictures in the
pixels of a windowed frame.
