// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::rendering::rhi {

// Semantic version of the public RHI contract in include/tessera/rendering/rhi/** (ADR-049).
// Bump major for breaking changes, minor for additive compatible changes. Backends must
// declare the version they implement (static_assert in backend sources) and report it via
// Device::capabilities().
// 1.1 (2026-11-13): additive `CommandList::copy_target_region` for the isolated-layer seam
// (issue #242, docs/design/gpu/offscreen-layers.md).
// 1.2 (2026-11-13): additive swapchain composite-alpha request (`SwapchainDesc::per_pixel_alpha`)
// and the resolved-mode query (`Swapchain::alpha_mode`/`supports_per_pixel_alpha`), glass-v1.md
// section 6 (issue #243).
// 1.3 (2026-11-13): additive sampled view of an offscreen render target
// (`CommandList::bind_sampled_target`, `RenderTargetDesc::filter`/`address`), the capability the
// glass composite draws with (issue #254, docs/design/gpu/offscreen-layers.md section 5).
// 1.4 (2026-11-14): additive `DeviceDesc::surface` (`SurfacePlatform`) selecting the presentation
// surface family, so a build that can present through both Xlib and Wayland picks the one the HAL
// window belongs to (issue #155, platform(linux) Wayland window + Vulkan surface).
// 1.5 (2026-11-18): additive `BlendMode::DualSource` (per-channel coverage, `src0 * src1 + dst *
// (1 - src1)`) and the capability that gates it, `Device::supports_dual_source_blend()`. The
// capability is pure virtual because a backend that cannot answer it cannot honour the contract;
// the fallback is grayscale coverage, so no frame changes (issue #471 slice 1).
// 1.6 (2026-11-18): additive `TextureDesc::levels` / `Texture::levels()` (a mip chain built from
// the uploaded base level at creation) and the capability that gates it,
// `Device::supports_texture_mipmaps(format)`; pure virtual so every backend answers (issue #491).
// 1.7 (2026-11-18): additive `CommandList::bind_texture_array` (one descriptor set holding an array
// of sampled images a shader indexes per vertex) and the capability that gates it,
// `Device::texture_array_capacity()`. The default is 0, which is the one-set-per-texture path every
// existing caller keeps (issue #480 part 2).
// 1.8 (2026-11-19): additive `Backend::Metal`, the native macOS/iOS backend (ADR-053). No existing
// enumerator changes value and no interface member changes, so a backend that does not implement
// Metal is unaffected; the enumerator exists so a Metal device can report itself honestly instead
// of borrowing another backend's name.
// 1.9 (2026-11-21): additive `Texture::write_region` and `TextureRegion` (one rectangle of an
// existing texture), so an atlas page whose glyph changed a few texels uploads those and not the
// whole page (issue #681). Pure virtual so every backend answers.
// 1.10 (2026-11-21): additive `SurfacePlatform::Android`, the presentation family for
// `VK_KHR_android_surface`. No existing enumerator changes value and no interface member changes,
// so a backend that never presents to an ANativeWindow is unaffected; the enumerator exists so an
// Android build can name its family instead of resolving to `NoPlatform` (issue #189).
// 1.11 (2026-11-22): every RHI `enum class` names an explicit `std::uint8_t` base type (issue
// #734). This is an ABI change, not a source one: no enumerator changes value, no member is added
// or removed, and every existing caller compiles unchanged, but `sizeof` of the enums and of the
// structs holding them shrinks (`RenderTargetDesc` 48 -> 40, `DeviceDesc` 16 -> 12). A backend
// compiled against 1.10 and linked against 1.11 headers would disagree about those layouts, so the
// minor moves even though the source contract is compatible.
// 1.12 (2026-11-22): additive `BufferUsage::Storage`, `CommandList::bind_storage_buffer`,
// `PipelineDesc::storage_buffer` and the capability that gates them,
// `Device::supports_storage_buffers()` (ADR-068 slice 1, issue #669). The enumerator is appended so
// no existing value changes; the capability is pure virtual so every backend answers. A backend
// answering false keeps the push-constant clip path and no frame changes.
// 1.13 (2026-11-22): documented the color-space contract the D2 policy was missing and moved
// presentation to UNORM (issue #791). No enumerator or member changes and every caller compiles
// unchanged: `TextureFormat`'s `*Srgb` values keep their meaning, but the header now states which
// side of the transfer function the pipeline is on, and a backend's surface-format choice changes
// accordingly. Behaviour-compatible for every caller that reads `Swapchain::format()`; the minor
// moves because the documented contract changed.
// 1.14 (2026-11-22): additive `MemoryCategory`, `MemoryCategoryStats`, `TextureDesc::category` and
// `DeviceMemoryStats::categories` (issue #703). memory-model-v1 section 4 asks for explicit
// per-category GPU budgets, and a budget needs a category to attach to: the allocator's totals say
// how much the device holds, not what it holds it for. The new fields are appended with defaults
// (`Other`, all-zero), so every existing caller compiles and behaves unchanged and a backend that
// does not fill the categories reports zeros rather than a wrong attribution. The minor moves
// because `DeviceMemoryStats` grew, which is an ABI change for anything that copies it by value.
// 1.15 (2026-11-22): additive `Pipeline::declares_storage_buffer()`, so a caller can ask whether
// the pipeline it is about to draw with reads a storage buffer before binding one (ADR-068 slice 3,
// issue #671). The default is false, which is the answer for every pipeline created without
// `PipelineDesc::storage_buffer`, so no existing backend or caller changes.
inline constexpr std::uint32_t kRhiVersionMajor = 1;
// 1.16 (2026-11-24): additive compute (issue #683, ADR-071):
// `ComputePipelineDesc`/`ComputePipeline`, `BufferDesc::gpu_read_write`,
// `CommandList::bind_compute_pipeline`/`bind_compute_buffer`/
// `compute_push_constants`/`dispatch`/`compute_barrier`/`copy_buffer` and the capability that gates
// them, `Device::supports_compute()`. Every new virtual has a default (false / throws), so no
// existing backend or caller changes; a backend answering false keeps its CPU path.
// 1.17 (2026-11-24): additive `CommandList::copy_buffer_to_texture`, `BufferTextureCopy`,
// `kTextureCopyRowAlignment`/`aligned_texture_copy_pitch`/`checked_buffer_texture_copy`
// (texture_region.hpp) and the capability that gates them, `Device::supports_buffer_texture_copy()`
// (ADR-072): the handoff from a compute pass's storage buffer to a texture a draw samples. The
// command defaults to throwing and the capability to false, so no existing backend or caller
// changes.
// 1.18 (2026-11-26): additive compute completion (issue #684, ADR-071): `ComputeCapabilities` and
// `Device::compute_capabilities()` (workgroup size/count limits, shared memory, optional subgroup
// size, indirect dispatch, buffer atomics) and `CommandList::dispatch_indirect`, with the null
// backend able to record compute (opt-in `create_null_compute_device`). The new virtuals default to
// zero/false/throws, so no existing backend or caller changes.
// 1.19 (2026-11-27): additive `BlendMode::DestinationIn` (`dst * src.a` on all four channels), the
// mask step of an isolated layer (issue #617, docs/design/gpu/offscreen-layers.md section 5.2).
// The enumerator is appended so no existing value changes; Vulkan, WebGPU, Metal and the null
// backend all express it with fixed blend factors, so there is no capability to query.
// 1.20 (2026-11-27): additive `Device::supports_analytic_gradients()` (ADR-076): the device's
// batched2d program evaluates a gradient per pixel from the frame record buffer, so one gradient
// layer is one quad. Not pure virtual and false by default, so no existing backend or caller
// changes; a backend answering false keeps the banded gradient fallback.
// 1.21 (2026-11-27): additive `BlendMode::SourceOut` and `BlendMode::Xor` (`src * (1 - dst.a)` and
// `src * (1 - dst.a) + dst * (1 - src.a)`), the combine step of a `mask-composite` layer that is
// not `add` (issue #617). Appended enumerators and fixed blend factors on every backend, so there
// is no capability to query.
// 1.22 (2026-11-27): additive `ComputePipelineDesc::shader_id` (issue #684): the WGSL registry name
// a backend without SPIR-V resolves a compute pipeline from. A new defaulted field, so no existing
// caller changes; Vulkan and null ignore it. WebGPU answers `supports_compute()` from this version.
// 1.23 (2026-11-29): additive `HeapBudget`, `HeapBudgets` (heap_budget.hpp) and
// `DeviceMemoryStats::heaps`: per-heap usage and OS budget for reporting (benchmark VRAM, issue
// slice bench-s3). The field is appended and defaults to zero heaps, so no caller or backend
// changes; `DeviceMemoryStats` grew, which is an ABI change for anything copying it by value.
// 1.24 (2026-11-30): additive `Swapchain::supports_oversized_present()`: the images may be larger
// than the window and are shown 1:1 from its top-left corner (ONE_TO_ONE present scaling), so a
// live resize inside them needs no new swapchain and exposes no uncovered edge. A defaulted virtual
// (false), so no backend or caller changes; Vulkan implements it with
// VK_KHR_swapchain_maintenance1.
// 1.25 (2026-12-01): additive `Swapchain::supports_copy_present()` (ADR-083): when true,
// `CommandList::copy_target_region` may write a swapchain image of that generation, so a window's
// persistent frame target is copied into the acquired image. A defaulted virtual (false) plus a
// relaxed precondition, so no caller changes; Vulkan answers it from TRANSFER_DST usage, WebGPU
// keeps false and still rejects a presentable destination. The same version adds the damage-only
// composite and its retention canary: `CommandList::copy_target_regions` (several regions, each to
// its own position, defaulting to one copy_target_region per region), `SwapchainDesc::
// present_readback` and `Swapchain::supports_present_readback()`, which let copy_target_region
// read an acquired image (Vulkan: TRANSFER_SRC usage, requested only when asked).
// 1.26 (2026-12-03): additive `Backend::D3D12`, the native Direct3D 12 backend for Windows
// (docs/design/gpu/d3d12-backend.md). The enumerator is appended so no existing value changes and
// no interface member changes, so a backend that does not implement D3D12 is unaffected; it exists
// so a D3D12 device reports itself honestly instead of borrowing another backend's name.
// 1.27 (2026-12-12): additive second sampled image: `PipelineDesc::second_sampled` (a pipeline
// layout declaring a second sampled set at `kSecondSampledSet`) and `CommandList::
// bind_sampled_target` at slot 1, gated by the defaulted `Device::supports_second_sampled_target()`
// (false). It is the two-image composite a `mix-blend-mode` needs (the layer and the backdrop at
// once, docs/design/gpu/offscreen-layers.md section 5.2g); Vulkan answers true, WebGPU, D3D12 and
// Metal answer false and refuse such pipelines, so a backend written before 1.27 keeps
// compositing blended layers as `normal` instead of sampling an unbound image.
// 1.28 (2026-12-14): the draw-3D seam (ADR-099, docs/design/viewer3d.md section 4):
// `TextureFormat:: Depth32Float`,
// `DepthState`/`CullMode`/`FrontFace`/`PrimitiveTopology`/`IndexType`,
// `PipelineDesc::depth`/`cull`/`front_face`/`topology`, `RenderTargetDesc::depth_attachment`/
// `depth_clear`, `RenderTarget::has_depth()`, `MemoryCategory::Model3D` (appended after `Other`),
// `CommandList::bind_index_buffer`/`draw_indexed` (defaulted to throwing) and the capability
// `Device::draw3d_capabilities()` (defaulted all-false). Every field defaults to the pre-1.28
// behaviour, so no existing backend or caller changes; kernels that do not implement 3D yet keep
// every 2D path and refuse the new requests (create_pipeline, create_render_target, draw_indexed).
// 1.29 (2026-12-18): additive `AllocationFailure` (device_status.hpp),
// `Device::report_allocation_failure()`/`Device::take_allocation_failure()` and the
// `device_memory.hpp` split of `DeviceMemoryStats` (issue #1790). The methods are concrete on
// `Device` with no backend overrides, and the memory statistics type is unchanged, so existing
// backends and callers compile and behave unchanged; the seam lets a rendering cache report a
// terminal allocation failure after evict-and-retry-once without naming appfw.
// 1.30 (2026-12-18): additive persistent pipeline cache surface (ADR-144, issue #1860):
// `DeviceIdentity`, `Device::device_identity()`, `Device::load_pipeline_cache()` and
// `Device::pipeline_cache_data()`. All defaulted on `Device`, so existing backends and callers
// compile and behave unchanged; a backend that implements them persists a driver pipeline cache
// blob keyed by the device/driver identity. Null implements it for tests, Vulkan and D3D12
// implement the driver blob.
// 1.31 (2026-12-18): additive abstract resource-state transitions (ADR-146, issue #1854):
// `ResourceState`, `ResourceStateTransition` (resource_state.hpp) and the defaulted
// `CommandList::transition_resources` batch. Empty batches are a no-op and the default throws for
// a non-empty batch; Vulkan, D3D12, WebGPU, Metal and null lower or record the states.
// 1.32 (2026-12-19): header-only split, no declaration, layout or enumerator change:
// `Extent2D`, `Offset2D`, `Rect`, `Color`, `Scissor`, `Viewport` and `Mat3` move to
// `rhi/geometry.hpp` (`types.hpp` includes it), so layout, paint and chart headers that read only
// geometry stop depending on the descriptor surface (build-time analysis, header reach).
// 1.33 (2026-12-20): additive `Backend::D3D11`, the reduced-feature Direct3D 11 backend for old
// Windows devices (ADR-150). Appended so no existing value changes; no interface member changes.
// 1.34 (2026-12-20): additive per-pass GPU timestamp pairs (ADR-146 landing 6, issue #1854):
// `CommandList::begin_gpu_pass_timestamps`, `write_gpu_pass_timestamp` and `gpu_pass_time_ms`, all
// defaulted to false/no-op on the base interface. A backend that does not implement them keeps
// its CPU timings and reports an unavailable sample; Vulkan implements the seam for lavapipe and
// hardware, the null backend records nothing. No existing declaration changes.
// 1.35 (2026-12-20): additive external texture import (issue #1302, V1-M3):
// `external_texture.hpp` (`ExternalHandleType`/`ExternalFenceType`, `ExternalTextureFormat`,
// `YuvMatrix`/`YuvRange`/`YuvColorInfo`, `ExternalTextureUsage`, `ExternalTextureDesc`,
// `ExternalTextureCaps`, `ExternalTextureError`, `ExternalTexture` and the shared
// `valid_external_texture_desc`), the defaulted `Device::external_texture_caps()` /
// `Device::import_external_texture()` pair and the defaulted
// `CommandList::bind_external_texture`. Every new virtual has a default (empty caps, `Unsupported`,
// throws), so existing backends and callers compile and behave unchanged; a form of external memory
// is never silently copied. Vulkan and D3D12 report their Windows interop when the extensions are
// present, WebGPU/Metal/D3D11 and a Vulkan build without them report nothing, and the null backend
// records the seam behind `create_null_external_texture_device`. The same version moves the
// resource wrappers (`Buffer`, `Texture`, `Pipeline`, `ComputePipeline`, `RenderTarget`) to
// `rhi/resources.hpp`, which `device.hpp` includes: header layout only, no declaration, layout or
// enumerator change (the 1.32 `geometry.hpp` precedent).
// 1.36 (2026-12-20): additive null-backend test control (issue #1860):
// `null::NullDeviceControl::wait_idle_calls()` records device-wide waits so the teardown test can
// prove the pipeline-cache path never calls `Device::wait_idle()`. A test-only seam: no production
// contract, default or behaviour changes, and every backend compiles unchanged.
// 1.37 (2026-12-22): additive NV12 sampling and per-list external-texture use (issue #1302):
// `PipelineDesc::nv12_sampled`, `Pipeline::samples_nv12()`, `CommandList::use_external_texture`,
// `ResourceStateTransition::external`, `ExternalTextureCaps::adapter_luid` and
// `kMaxExternalTexturesPerList`. All appended with defaults (false, null, 0, throws). The contract
// of `bind_external_texture` is relaxed (legal inside a render pass), and the acquire/release edges
// belong to the list that uses the texture, applied at its submission on every backend.
// 1.38 (2026-12-22): additive colour description of external NV12 textures (issue #1902):
// `YuvPrimaries`, `YuvTransfer`, `ChromaSiting` and the trailing `YuvColorInfo` fields
// `primaries`, `transfer` and `siting`. Pixel output of an unchanged caller moves in two corrected
// cases: chroma is left-sited by default (it was sampled as centre-sited; `Center` restores that),
// and the BT.2020 matrix implies BT.2020 primaries, now converted to BT.709 (`Bt709` opts out).
// 1.39 (2026-12-22): additive video import forms (issue #1902): `ExternalTextureFormat::P010`,
// `ExternalTextureDesc::chroma_handle` (the planes as two single-plane textures),
// `ExternalTextureCaps::p010`/`nv12_split`/`p010_split`/`imports()`, `YuvColorInfo::peak_nits` and
// `is_yuv_format`. All appended with defaults. One caller-visible correction: Vulkan answers
// `nv12` false on a driver whose plane layout is not known to match Direct3D's (it lost the device
// on NVIDIA); such a device takes the split form.
inline constexpr std::uint32_t kRhiVersionMinor = 39;
inline constexpr std::uint32_t kRhiVersion = (kRhiVersionMajor << 16) | kRhiVersionMinor;

} // namespace tessera::rendering::rhi
