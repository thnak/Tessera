// SPDX-License-Identifier: MIT
//
// The null backend's render target, shared by `null_device.cpp` (creation) and the command lists
// that record passes into it (`null_commands.cpp`, `null_draw3d.cpp`). Private to the null
// backend: nothing outside `src/rendering/null` includes it.

#pragma once

#include "tessera/rendering/rhi/device.hpp"

#include <stdexcept>
#include <utility>

namespace tessera::rendering::null {

class NullRenderTarget final : public rhi::RenderTarget {
public:
    explicit NullRenderTarget(rhi::RenderTargetDesc desc)
        : desc_(std::move(desc)) {
        if (!rhi::is_supported_sample_count(desc_.sample_count)) {
            throw std::invalid_argument("NullRenderTarget: unsupported sample count");
        }
        if (!rhi::is_valid_depth_clear(desc_.depth_clear)) {
            throw std::invalid_argument("NullRenderTarget: depth_clear must be in [0, 1]");
        }
        if (desc_.format == rhi::TextureFormat::Depth32Float) {
            throw std::invalid_argument(
                "NullRenderTarget: Depth32Float is a depth attachment, never a color format");
        }
    }

    [[nodiscard]] rhi::Extent2D extent() const override {
        return desc_.extent;
    }
    [[nodiscard]] rhi::TextureFormat format() const override {
        return desc_.format;
    }
    [[nodiscard]] std::uint32_t sample_count() const override {
        return desc_.sample_count;
    }
    [[nodiscard]] rhi::Filter filter() const override {
        return desc_.filter;
    }
    [[nodiscard]] rhi::AddressMode address() const override {
        return desc_.address;
    }
    [[nodiscard]] bool has_depth() const override {
        return desc_.depth_attachment;
    }

    // Content tracking, as in the Vulkan backend: a target holds known pixels only once a render
    // pass closed on it or a copy/blit wrote it, and only then may it be read or sampled.
    void mark_content_initialized() const {
        content_initialized_ = true;
    }
    [[nodiscard]] bool content_initialized() const {
        return content_initialized_;
    }

private:
    rhi::RenderTargetDesc desc_;
    mutable bool content_initialized_ = false;
};

// The null backend's own target type. A command list only ever records null targets, so a failed
// cast means a caller mixed backends (a programming error the RHI docs call out).
inline const NullRenderTarget* as_null_target(const rhi::RenderTarget& target) {
    return dynamic_cast<const NullRenderTarget*>(&target);
}

inline void mark_target_content(const rhi::RenderTarget& target) {
    if (const NullRenderTarget* concrete = as_null_target(target)) {
        concrete->mark_content_initialized();
    }
}

} // namespace tessera::rendering::null
