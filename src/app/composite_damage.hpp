// SPDX-License-Identifier: MIT
//
// Per swapchain image bookkeeping of the ADR-083 damage-only composite (decision point 5). The
// frame target holds the latest frame; each swapchain image holds the frame that was last copied or
// painted into it, so an image acquired again only misses the damage of the frames since then.
// Instead of recording an age per image and replaying a damage history, every frame's damage is
// appended to the list of every image, and an image's list is cleared when the image is written.
// The composite then copies exactly the acquired image's list.
//
// An image is "full" (copy everything) when its list overflows, after a frame that changed the
// whole target (a full redraw into the target, a frame painted directly or through another
// offscreen path), and from the start of a swapchain generation, whose images hold nothing the
// window wrote.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

class CompositeDamage {
public:
    // The most regions an image collects before it is copied whole. Small because each region is
    // one copy rectangle and a long list means the window changed in many places anyway.
    static constexpr std::size_t kMaxRegions = 16;

    // A new swapchain generation of `image_count` images: every image is full and unwritten. Sizes
    // the per-image lists here, never on a frame.
    void reset(std::uint32_t image_count);

    // A frame changed these regions of the frame target (pixels, inside the target): every image
    // now misses them. A region already covered by one in an image's list is not added again.
    void add(std::span<const rhi::Scissor> damage);
    // A frame changed the whole target, or wrote an image without the target: every image is full.
    void add_full();

    // The image was written this frame (a composite or a direct paint): it misses nothing now.
    void mark_written(std::uint32_t image);

    [[nodiscard]] bool full(std::uint32_t image) const;
    // True once the image was written in this generation, so its contents are the window's.
    [[nodiscard]] bool written(std::uint32_t image) const;
    // The regions `image` misses; meaningful only when !full(image).
    [[nodiscard]] std::span<const rhi::Scissor> missing(std::uint32_t image) const;

private:
    struct Image {
        std::array<rhi::Scissor, kMaxRegions> regions{};
        std::uint32_t count = 0;
        bool full = true;
        bool written = false;
    };

    [[nodiscard]] const Image* find(std::uint32_t image) const;

    std::vector<Image> images_;
};

} // namespace tessera::app::detail
