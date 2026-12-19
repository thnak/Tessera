// SPDX-License-Identifier: MIT
//
// What the batches of one flush have already set on the command list, so the next batch records
// only what differs. A batch exists because something differed from the one before it, so most
// batches change one of scissor, clip state and texture and leave the others alone; re-recording
// the rest costs a recorded command each, which the driver allocates and later frees (about a fifth
// of the cache misses of a 3,000-row hover frame on lavapipe).
//
// The cache is valid for one flush and one pipeline: the first batch, and the first after a
// pipeline switch (another layout, so the pushed block and the bound sets no longer apply), report
// every state as changed. It owns no GPU state and records nothing; the renderer asks and then
// records.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>

namespace tessera::rendering::gpu::detail {

class BatchStateCache {
public:
    // Forget everything: the next query of each kind answers "changed".
    void invalidate() noexcept {
        known_ = false;
    }

    // Each query compares against what the previous `note` stored. They do not store anything
    // themselves, so the three can be asked in any order for the same batch.
    [[nodiscard]] bool scissor_changed(const rhi::Scissor& scissor) const noexcept {
        return !known_ || scissor.x != scissor_.x || scissor.y != scissor_.y ||
               scissor.width != scissor_.width || scissor.height != scissor_.height;
    }
    [[nodiscard]] bool clip_changed(std::uint32_t clip_state) const noexcept {
        return !known_ || clip_state != clip_state_;
    }
    // A texture-array batch binds the frame's array once; a single-texture batch re-binds only when
    // the texture differs.
    [[nodiscard]] bool textures_changed(const rhi::Texture* texture, bool array) const noexcept {
        return !known_ || array != array_ || (!array && texture != texture_);
    }

    // Records that the batch's state is now set.
    void note(const rhi::Scissor& scissor, std::uint32_t clip_state, const rhi::Texture* texture,
              bool array) noexcept {
        known_ = true;
        scissor_ = scissor;
        clip_state_ = clip_state;
        texture_ = texture;
        array_ = array;
    }

private:
    bool known_ = false;
    rhi::Scissor scissor_;
    std::uint32_t clip_state_ = 0;
    const rhi::Texture* texture_ = nullptr;
    bool array_ = false;
};

} // namespace tessera::rendering::gpu::detail
