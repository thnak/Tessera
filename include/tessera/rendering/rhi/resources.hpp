// SPDX-License-Identifier: MIT
//
// The RHI resource wrappers a `Device` creates and a `CommandList` consumes (RHI 1.35 header split,
// the RHI 1.32 `geometry.hpp` precedent): `Buffer`, `Texture`, `Pipeline`, `ComputePipeline` and
// `RenderTarget`. `device.hpp` includes this header, so every existing caller compiles unchanged
// and no declaration, layout or enumerator moves.

#pragma once

#include "tessera/rendering/rhi/texture_region.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::rendering::rhi {

class Buffer {
public:
    virtual ~Buffer() = default;
    [[nodiscard]] virtual std::size_t size() const = 0;
    // Both throw std::out_of_range when [offset, offset + size) does not lie inside the buffer,
    // and std::runtime_error if the memory cannot be mapped.
    virtual void write(const void* data, std::size_t size, std::size_t offset = 0) = 0;
    virtual void read(void* data, std::size_t size, std::size_t offset = 0) const = 0;
};

class Texture {
public:
    virtual ~Texture() = default;
    [[nodiscard]] virtual Extent2D extent() const = 0;
    [[nodiscard]] virtual TextureFormat format() const = 0;
    // 1 or 4 (MSAA storage resource); multisampled textures cannot be sampled by the 2D pipeline.
    [[nodiscard]] virtual std::uint32_t sample_count() const {
        return 1;
    }
    // Mip levels the texture was created with (RHI 1.6); 1 unless `TextureDesc::levels` asked more.
    [[nodiscard]] virtual std::uint32_t levels() const {
        return 1;
    }
    // Uploads one tightly packed image (offset 0, extent.width * extent.height * bytes-per-pixel).
    // Dynamic atlas updates use this instead of recreating the GPU resource. Only valid for
    // sample_count == 1.
    virtual void write(const void* data, std::size_t size) = 0;
    // Uploads one rectangle (RHI 1.9). `data` points at the region's first texel; `row_pitch` is
    // the byte distance between two source rows (0 = tightly packed). Validation is
    // `checked_region_pitch` (texture_region.hpp): a region outside the extent throws
    // std::out_of_range, a short pitch or a null `data` std::invalid_argument, an empty region
    // writes nothing. Only for sample_count == 1 and levels == 1, like `write`. Pure virtual
    // because a backend that cannot honour it would silently re-upload everything.
    virtual void write_region(const TextureRegion& region, const void* data,
                              std::size_t row_pitch) = 0;
};

class Pipeline {
public:
    virtual ~Pipeline() = default;
    // Sample count the pipeline was created for; it must equal the target's sample count.
    [[nodiscard]] virtual std::uint32_t sample_count() const {
        return 1;
    }
    // True when the pipeline's layout declares the read-only storage buffer set
    // (`PipelineDesc::storage_buffer`, RHI 1.12, ADR-068), so a caller binding a storage buffer
    // asks this first: binding one it does not declare is an error, not a no-op.
    [[nodiscard]] virtual bool declares_storage_buffer() const {
        return false;
    }
    // True when the program converts an NV12 external texture (`PipelineDesc::nv12_sampled`, RHI
    // 1.37); only such a pipeline can have one bound, and it can have nothing else bound.
    [[nodiscard]] virtual bool samples_nv12() const {
        return false;
    }
};

// A compiled compute pipeline plus the one descriptor set its buffers are bound through (RHI 1.16).
class ComputePipeline {
public:
    virtual ~ComputePipeline() = default;
    [[nodiscard]] virtual std::uint32_t storage_buffer_count() const = 0;
};

class RenderTarget {
public:
    virtual ~RenderTarget() = default;
    [[nodiscard]] virtual Extent2D extent() const = 0;
    [[nodiscard]] virtual TextureFormat format() const = 0;
    // 1 or 4. A 4x target owns a multisample render image plus a 1-sample resolve image; readback
    // and sampling observe the resolved image.
    [[nodiscard]] virtual std::uint32_t sample_count() const {
        return 1;
    }

    // True for swapchain images, which must end in PRESENT_SRC instead of a transfer layout.
    [[nodiscard]] virtual bool presentable() const {
        return false;
    }

    // Sampler state the target is read with when `CommandList::bind_sampled_target` binds it as a
    // texture (RHI 1.3). A target is created with it (`RenderTargetDesc::filter`/`address`), so the
    // bind itself allocates nothing; the defaults are linear filtering with clamp-to-edge
    // addressing. Every backend reports the state its target was created with.
    [[nodiscard]] virtual Filter filter() const {
        return Filter::Linear;
    }
    [[nodiscard]] virtual AddressMode address() const {
        return AddressMode::ClampToEdge;
    }

    // True when the target owns a depth attachment (`RenderTargetDesc::depth_attachment`, RHI
    // 1.28): the pass drawn into it may bind a pipeline with depth test/write (rule 2). Depth is
    // created and owned with the target, never sampled in V1, and cleared to `depth_clear`.
    [[nodiscard]] virtual bool has_depth() const {
        return false;
    }
};

} // namespace tessera::rendering::rhi
