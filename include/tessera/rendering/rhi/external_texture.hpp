// SPDX-License-Identifier: MIT
//
// External texture import (RHI 1.35, issue #1302): a texture whose pixels are produced outside
// Tessera (a platform video decoder, a camera, a native surface) and sampled by Tessera's draws
// without a CPU copy. No vendor API type appears here: a handle is an integer plus a kind tag, the
// rule ADR-137 states for every OS-handle crossing of the RHI seam. The import direction (the RHI
// consumes a producer's handle) is the one issue #1302 decides; ADR-137's export direction is a
// separate surface.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>

namespace tessera::rendering::rhi {

// The producer API a handle comes from. Only the NT-handle families the first slice imports are
// named; Android `AHardwareBuffer`, Linux dma-buf and iOS surfaces follow with their platforms.
enum class ExternalHandleType : std::uint8_t {
    None,
    // An `ID3D11Texture2D` created with `D3D11_RESOURCE_MISC_SHARED_NTHANDLE` and shared as an NT
    // handle (the Media Foundation decoder's output, issue #1303).
    D3D11Texture,
    // An `ID3D12Resource` created with `D3D12_HEAP_FLAG_SHARED` and shared as an NT handle.
    D3D12Resource,
};

// The shared timeline fence the producer signals and the renderer waits on.
enum class ExternalFenceType : std::uint8_t { None, D3D12Fence };

enum class ExternalTextureFormat : std::uint8_t {
    Bgra8Unorm,
    Rgba8Unorm,
    // Two-plane 4:2:0: an R8 luma plane at the full extent and an R8G8 chroma plane at half width
    // and height. `extent` is the luma extent and both dimensions must be even.
    Nv12,
    // NV12 with 10-bit samples in the upper bits of 16 (RHI 1.39): R16 luma and R16G16 chroma.
    P010,
};

// The two-plane 4:2:0 formats, which an NV12 pipeline samples and `YuvColorInfo` describes.
[[nodiscard]] constexpr bool is_yuv_format(ExternalTextureFormat format) noexcept {
    return format == ExternalTextureFormat::Nv12 || format == ExternalTextureFormat::P010;
}

// The YUV-to-RGB conversion the descriptor asks for; it applies to NV12 and P010 only. A producer
// copies the fields from the stream and leaves a field at its default when the stream says nothing.
enum class YuvMatrix : std::uint8_t { Bt601, Bt709, Bt2020 };
enum class YuvRange : std::uint8_t { Limited, Full };
// The gamut of the decoded RGB (RHI 1.38). BT.2020 is converted to BT.709, the gamut every draw
// uses; `Bt709` is also the value for BT.601-era primaries, which are shown unconverted.
enum class YuvPrimaries : std::uint8_t {
    Unspecified, // BT.2020 with the BT.2020 matrix or an HDR transfer, else BT.709
    Bt709,
    Bt2020,
};
// The transfer function of the decoded RGB (RHI 1.38). PQ and HLG are tone-mapped to SDR.
enum class YuvTransfer : std::uint8_t {
    Sdr, // BT.601, BT.709 and BT.2020 SDR: shown as the display's own curve
    Pq,  // SMPTE ST 2084
    Hlg, // ARIB STD-B67
};
// Where a 4:2:0 chroma sample sits in its 2x2 luma block (RHI 1.38; the H.264/H.265
// `chroma_sample_loc_type` is in the comments).
enum class ChromaSiting : std::uint8_t {
    Left,    // 0, on the left column, between the rows: MPEG-2, H.264 and H.265 without a location
    Center,  // 1, the middle of the block: JPEG and MPEG-1
    TopLeft, // 2, on the top-left luma sample: BT.2020 and BT.2100 (UHD and HDR) streams
};

struct YuvColorInfo {
    YuvMatrix matrix = YuvMatrix::Bt709;
    YuvRange range = YuvRange::Limited;
    YuvPrimaries primaries = YuvPrimaries::Unspecified;
    YuvTransfer transfer = YuvTransfer::Sdr;
    ChromaSiting siting = ChromaSiting::Left;
    // The brightest light of a PQ stream in cd/m2, from its luminance metadata (RHI 1.39); 0 when
    // the stream names none, which assumes 1000. Tone mapping ends there.
    float peak_nits = 0.0f;
};

// What an import is for. An external texture is produced elsewhere and sampled only; a descriptor
// that asks to render into one is refused (`ExternalTextureError::SampledOnly`), never silently
// treated as a sampled binding.
enum class ExternalTextureUsage : std::uint8_t { Sampled, RenderTarget };

struct ExternalTextureDesc {
    ExternalHandleType handle_type = ExternalHandleType::None;
    // The shared NT handle value the producer owns. The import borrows it; the caller keeps its own
    // reference for the import's lifetime.
    std::uint64_t handle = 0;
    // The chroma plane of an NV12 or P010 picture shared as two textures (RHI 1.39): `handle` is
    // then a single-plane R8 or R16 texture of `extent` and this one R8G8 or R16G16 at half of it.
    // 0 when `handle` is one two-plane texture. `ExternalTextureCaps` says which form a device
    // takes.
    std::uint64_t chroma_handle = 0;
    // The shared timeline fence handle, or 0 with `fence_type == None` for a producer that
    // synchronizes CPU-side. The renderer never blocks the CPU on it (ADR-021).
    ExternalFenceType fence_type = ExternalFenceType::None;
    std::uint64_t fence_handle = 0;
    Extent2D extent;
    ExternalTextureFormat format = ExternalTextureFormat::Bgra8Unorm;
    YuvColorInfo color;
    ExternalTextureUsage usage = ExternalTextureUsage::Sampled;
};

// Whether a descriptor's shape is well formed, before device support is consulted: a named handle
// type and a non-zero handle, a non-zero extent, an even NV12 or P010 extent, a chroma handle only
// with those formats, and a fence handle exactly when a fence type is named. Every backend refuses
// a malformed descriptor with `ExternalTextureError::InvalidArgument`.
[[nodiscard]] constexpr bool valid_external_texture_desc(const ExternalTextureDesc& desc) noexcept {
    if (desc.handle_type == ExternalHandleType::None || desc.handle == 0) {
        return false;
    }
    if (desc.extent.width == 0 || desc.extent.height == 0) {
        return false;
    }
    if ((desc.fence_type == ExternalFenceType::None) != (desc.fence_handle == 0)) {
        return false;
    }
    if (is_yuv_format(desc.format)) {
        return desc.extent.width % 2 == 0 && desc.extent.height % 2 == 0;
    }
    return desc.chroma_handle == 0;
}

// What a device can import (RHI 1.35). The only authority; a caller never infers a handle or format
// from the backend name. Zero-init is "nothing", so a backend written before this version answers
// honestly without a change. A backend without the platform's interop extensions reports exactly
// that and `import_external_texture` answers `Unsupported`; there is no fallback copy in this
// slice.
struct ExternalTextureCaps {
    bool d3d11_texture = false;  // ExternalHandleType::D3D11Texture
    bool d3d12_resource = false; // ExternalHandleType::D3D12Resource
    bool bgra8 = false;
    bool rgba8 = false;
    bool nv12 = false; // import_external_texture accepts an NV12 handle
    // `CommandList::bind_external_texture` can sample NV12 and P010 (the Y/UV conversion path), in
    // every form that is importable. Kept apart from the import flags so a working import is never
    // reported as a sampling path that does not exist yet.
    bool nv12_sampling = false;
    // The shared-fence acquire/release handshake works. False means the caller synchronizes
    // CPU-side and acquire/release are no-ops.
    bool fence_sync = false;
    // The DXGI adapter LUID (`HighPart << 32 | LowPart`) of this device, 0 when it has none (RHI
    // 1.37). A shared handle opens only on the adapter that made it, so a producer creates its
    // D3D11/D3D12 device on this adapter; on a machine with two GPUs the default one can differ.
    std::uint64_t adapter_luid = 0;
    // RHI 1.39. `nv12` and `p010` are one two-plane texture; the `_split` forms are two
    // single-plane ones (`ExternalTextureDesc::chroma_handle`). A driver may take only the split
    // form, because no specification makes two APIs lay out the planes of one texture alike.
    bool p010 = false;
    bool nv12_split = false;
    bool p010_split = false;

    // Whether a texture of this format and form can be imported.
    [[nodiscard]] constexpr bool imports(ExternalTextureFormat format, bool split) const noexcept {
        switch (format) {
        case ExternalTextureFormat::Bgra8Unorm:
            return bgra8 && !split;
        case ExternalTextureFormat::Rgba8Unorm:
            return rgba8 && !split;
        case ExternalTextureFormat::Nv12:
            return split ? nv12_split : nv12;
        case ExternalTextureFormat::P010:
            return split ? p010_split : p010;
        }
        return false;
    }
};

// External textures one command list may use (RHI 1.37); a list over it throws, never drops an
// edge.
inline constexpr std::uint32_t kMaxExternalTexturesPerList = 16;

enum class ExternalTextureError : std::uint8_t {
    Unsupported,     // the device does not import this handle type or format
    InvalidArgument, // malformed descriptor (`valid_external_texture_desc`)
    SampledOnly,     // usage == RenderTarget; an imported texture is never writable
    DeviceLost,
    Backend, // the platform API rejected the handle
};

// An imported texture, sampled by the draws that follow `CommandList::bind_external_texture`. It is
// not a `Texture` and not a `RenderTarget`: an upload or a render pass cannot name it, which is the
// structural half of the sampled-only rule. It owns the import for its lifetime; destroying it
// releases the API object, not the producer's memory. It must outlive the submission call of every
// list that uses it; from then on the backend keeps the API object until the GPU is done.
class ExternalTexture {
public:
    virtual ~ExternalTexture() = default;
    [[nodiscard]] virtual Extent2D extent() const = 0;
    [[nodiscard]] virtual ExternalTextureFormat format() const = 0;
    [[nodiscard]] virtual YuvColorInfo color() const = 0;

    // Per-frame handshake with the producer's timeline fence, when the import named one. Both calls
    // queue a GPU edge on this texture; the next submitted command list that uses the texture
    // (`CommandList::use_external_texture`, implied by a bind) carries them. Call both before that
    // list is submitted, in either order relative to recording. Neither blocks the CPU (ADR-021).
    //
    // The producer signals `producer_value` when its frame is complete; the list waits for it. The
    // producer must have queued that signal before the list is submitted: D3D11 refuses to signal a
    // value once a queue holds a signal for a later one, which is what release() adds. A picture
    // shown for several frames, or by several quads of one list, repeats the pair with the last
    // released value; the list then waits once and signals the last value.
    virtual void acquire(std::uint64_t producer_value) = 0;
    // The list signals the returned value (the acquired one plus 1) when it completes; the producer
    // waits for it before it rewrites the texture. Call it only for a frame whose list uses the
    // texture: an edge no list carries is never signalled. Returns 0 without a fence or an acquire.
    [[nodiscard]] virtual std::uint64_t release() = 0;
};

} // namespace tessera::rendering::rhi
