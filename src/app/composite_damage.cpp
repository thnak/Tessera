// SPDX-License-Identifier: MIT

#include "composite_damage.hpp"

#include <cstddef>

namespace tessera::app::detail {
namespace {

bool contains(const rhi::Scissor& outer, const rhi::Scissor& inner) {
    return inner.x >= outer.x && inner.y >= outer.y &&
           std::int64_t{inner.x} + inner.width <= std::int64_t{outer.x} + outer.width &&
           std::int64_t{inner.y} + inner.height <= std::int64_t{outer.y} + outer.height;
}

} // namespace

void CompositeDamage::reset(std::uint32_t image_count) {
    images_.assign(image_count, Image{});
}

void CompositeDamage::add(std::span<const rhi::Scissor> damage) {
    for (Image& image : images_) {
        for (const rhi::Scissor& region : damage) {
            if (image.full) {
                break;
            }
            bool covered = false;
            for (std::uint32_t i = 0; i < image.count && !covered; ++i) {
                covered = contains(image.regions[i], region);
            }
            if (covered) {
                continue;
            }
            if (image.count == kMaxRegions) {
                image.full = true;
                image.count = 0;
                break;
            }
            image.regions[image.count++] = region;
        }
    }
}

void CompositeDamage::add_full() {
    for (Image& image : images_) {
        image.full = true;
        image.count = 0;
    }
}

void CompositeDamage::mark_written(std::uint32_t image) {
    if (image < images_.size()) {
        images_[image].full = false;
        images_[image].count = 0;
        images_[image].written = true;
    }
}

const CompositeDamage::Image* CompositeDamage::find(std::uint32_t image) const {
    return image < images_.size() ? &images_[image] : nullptr;
}

bool CompositeDamage::full(std::uint32_t image) const {
    const Image* found = find(image);
    return found == nullptr || found->full;
}

bool CompositeDamage::written(std::uint32_t image) const {
    const Image* found = find(image);
    return found != nullptr && found->written;
}

std::span<const rhi::Scissor> CompositeDamage::missing(std::uint32_t image) const {
    const Image* found = find(image);
    if (found == nullptr) {
        return {};
    }
    return std::span<const rhi::Scissor>(found->regions.data(), found->count);
}

} // namespace tessera::app::detail
