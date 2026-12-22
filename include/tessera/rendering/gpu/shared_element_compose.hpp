// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/offscreen_target_pool.hpp"
#include "tessera/rendering/gpu/view_transition_images.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::rendering::gpu {

// Shared-element group snapshots and their composite (docs/specs/element-transitions-v1.md
// sections 4.3, 4.4 and 9, issue #1811). It shares the view-transition root pair's target pool and
// byte budget so the root and every group stay within viewTransitionMaxMb together, and records
// one fullscreen pass per group reading that group's old and new snapshot targets (RHI 1.27's
// second sampled target) before writing straight alpha over the root composite already in the
// destination.

struct SharedElementGroupStyle {
    float box_x = 0.0f;
    float box_y = 0.0f;
    float box_w = 0.0f;
    float box_h = 0.0f;
    float old_x = 0.0f;
    float old_y = 0.0f;
    float old_w = 0.0f;
    float old_h = 0.0f;
    float new_x = 0.0f;
    float new_y = 0.0f;
    float new_w = 0.0f;
    float new_h = 0.0f;
    float old_opacity = 0.0f;
    float new_opacity = 0.0f;
    bool has_clip = false;
    float clip_x = 0.0f;
    float clip_y = 0.0f;
    float clip_w = 0.0f;
    float clip_h = 0.0f;
    // Developer `::view-transition-group(<name>)` overrides applied at composition.
    float opacity = 1.0f;
    float translate_x = 0.0f;
    float translate_y = 0.0f;
    float scale_x = 1.0f;
    float scale_y = 1.0f;
};

// The block `shared_element_group.frag` reads (112 bytes, every vec4 16-byte aligned).
struct SharedElementGroupPushConstants {
    float window[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    float box[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float old_dest[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float new_dest[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float weights[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float clip[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float transform[4] = {0.0f, 0.0f, 1.0f, 1.0f};
};

static_assert(sizeof(SharedElementGroupPushConstants) == 112,
              "shared-element group push constants must match the shader's 112-byte block");

enum class SharedElementAcquireResult : std::uint8_t {
    Ok,
    Unsupported,
    Budget,
    AllocationFailed,
};

struct SharedElementCompositorStats {
    std::uint64_t groups_acquired = 0;
    std::uint64_t budget_refused = 0;
    std::uint64_t allocation_failed = 0;
    std::uint64_t captures = 0;
    std::uint64_t capture_refused = 0;
    std::uint64_t groups_composed = 0;
    std::uint64_t compose_refused = 0;
};

// Single-threaded, call from the UI thread like the pool. All members are borrowed and must
// outlive this: `pool` supplies the budget and render-target format, `images` records whether the
// root pair is held and at what extent, `group_pipeline` (optional) is created from
// `vulkan::shared_element_group_pipeline_desc(pool.format())`.
class SharedElementCompositor {
public:
    SharedElementCompositor(rhi::Device& device, OffscreenTargetPool& pool,
                            ViewTransitionImages& images, rhi::Pipeline* group_pipeline,
                            std::uint64_t max_bytes = 64ull * 1024ull * 1024ull);

    SharedElementCompositor(const SharedElementCompositor&) = delete;
    SharedElementCompositor& operator=(const SharedElementCompositor&) = delete;

    // True when the group pipeline exists single-sampled and the device can bind the second
    // sampled target the group shader reads.
    [[nodiscard]] bool supported() const;
    // Replaces the group pipeline (borrowed), for a caller that builds it later.
    void set_group_pipeline(rhi::Pipeline* pipeline) noexcept {
        group_pipeline_ = pipeline;
    }

    // Creates a group snapshot of `extent_px` at each side's own rect extent. The size is
    // charged to the pool and the byte budget together with the root pair; Budget is returned
    // without creating anything, and the caller treats that name as unnamed.
    [[nodiscard]] SharedElementAcquireResult acquire_group(std::string_view name, bool into_new,
                                                           rhi::Extent2D extent_px);
    [[nodiscard]] const rhi::RenderTarget* group_image(std::string_view name, bool into_new) const;

    // Marks the group snapshot as read or written by `frame_index`, the retirement point of
    // `release_all()`. The driver renders directly into the snapshot rather than copying into it.
    void note_used(std::string_view name, std::uint64_t frame_index);

    // Copies a same-extent single-sample source into a group's old or new snapshot. False records
    // nothing.
    [[nodiscard]] bool capture_group(rhi::CommandList& commands, std::string_view name,
                                     const rhi::RenderTarget& source, bool into_new,
                                     std::uint64_t frame_index);

    // Records one group composite over the destination, which must match the root images' extent.
    // The pipeline is bound and both snapshots are sampled outside a render pass, then the pass is
    // opened with LoadOp::Load, drawn once and closed. False records nothing.
    [[nodiscard]] bool compose_group(rhi::CommandList& commands,
                                     const rhi::RenderTarget& destination,
                                     const rhi::RenderTargetDesc& destination_desc,
                                     std::string_view name, const SharedElementGroupStyle& style,
                                     std::uint64_t frame_index);

    // Retires every held snapshot through the pool (frames in flight keep reading it until the
    // pool's rotation). Idempotent; `complete` destroys them at once when no frame reads them.
    void release_all(bool complete = false);

    [[nodiscard]] std::uint64_t charged_bytes() const {
        return group_bytes_;
    }
    [[nodiscard]] std::size_t group_count() const {
        return groups_.size();
    }
    [[nodiscard]] const SharedElementCompositorStats& stats() const {
        return stats_;
    }

private:
    struct GroupImages {
        std::string name;
        std::unique_ptr<rhi::RenderTarget> old_image;
        std::unique_ptr<rhi::RenderTarget> new_image;
        rhi::Extent2D old_extent;
        rhi::Extent2D new_extent;
        std::uint64_t old_bytes = 0;
        std::uint64_t new_bytes = 0;
        std::uint64_t last_used_frame = 0;
    };
    [[nodiscard]] GroupImages* find_group(std::string_view name);
    [[nodiscard]] const GroupImages* find_group(std::string_view name) const;
    static SharedElementGroupPushConstants push_constants(rhi::Extent2D extent,
                                                          const SharedElementGroupStyle& style,
                                                          bool has_old, bool has_new);

    rhi::Device* device_ = nullptr;
    OffscreenTargetPool* pool_ = nullptr;
    ViewTransitionImages* images_ = nullptr;
    rhi::Pipeline* group_pipeline_ = nullptr;
    std::uint64_t max_bytes_ = 0;
    std::uint64_t group_bytes_ = 0;
    std::vector<GroupImages> groups_;
    SharedElementCompositorStats stats_;
};

} // namespace tessera::rendering::gpu
