// SPDX-License-Identifier: MIT

#include "retention_canary.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <exception>
#include <numeric>

namespace tessera::app::detail {
namespace {

bool overlaps(const rhi::Scissor& a, const rhi::Scissor& b) {
    return std::int64_t{a.x} < std::int64_t{b.x} + b.width &&
           std::int64_t{b.x} < std::int64_t{a.x} + a.width &&
           std::int64_t{a.y} < std::int64_t{b.y} + b.height &&
           std::int64_t{b.y} < std::int64_t{a.y} + a.height;
}

// Visits every cell of an n-cell grid in a spread-out order: a stride coprime with n.
std::uint32_t coprime_stride(std::uint32_t n) {
    std::uint32_t stride = n / RetentionCanary::kTiles + 1U;
    while (std::gcd(stride, n) != 1U) {
        ++stride;
    }
    return stride;
}

} // namespace

void RetentionCanary::reset() {
    verdict_ = Verdict::Unverified;
    image_count_ = 0;
    covered_ = 0;
    passes_ = 0;
    skips_ = 0;
    probes_ = 0;
    since_probe_ = 0;
    pending_ = false;
    probe_.reset();
    buffer_.reset();
    pixels_.clear();
}

void RetentionCanary::reset_images(std::uint32_t image_count) {
    image_count_ = image_count;
    if (verdict_ == Verdict::Unverified) {
        covered_ = 0;
        passes_ = 0;
    }
}

bool RetentionCanary::ensure_resources(rhi::Device& device, rhi::TextureFormat format) {
    if (probe_ != nullptr && probe_->format() == format) {
        return true;
    }
    bytes_per_pixel_ = format == rhi::TextureFormat::R8Unorm ? 1U : 4U;
    rhi::RenderTargetDesc desc;
    desc.extent = {kTile * kTiles, kTile * 2U};
    desc.format = format;
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    const std::size_t bytes =
        static_cast<std::size_t>(desc.extent.width) * desc.extent.height * bytes_per_pixel_;
    try {
        probe_ = device.create_render_target(desc);
        buffer_ = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    } catch (const std::exception&) {
        // A refusal is a value (ADR-025 boundary): without a probe nothing is verified, so the
        // window keeps copying the whole target.
        probe_.reset();
        buffer_.reset();
    }
    if (probe_ == nullptr || buffer_ == nullptr) {
        verdict_ = Verdict::Failed;
        return false;
    }
    pixels_.assign(bytes, 0);
    return true;
}

bool RetentionCanary::record(rhi::Device& device, rhi::CommandList& commands,
                             const rhi::RenderTarget& image, const rhi::RenderTarget& target,
                             std::span<const rhi::Scissor> changed, rhi::Extent2D region,
                             std::uint32_t image_index, std::size_t slot) {
    if (!ready() || image_index >= 32U) {
        return false;
    }
    // The probe stays pending for a frame slot's round trip, which can line up with the image
    // rotation and keep landing on one image; an image that already passed waits a few frames so
    // another one gets probed.
    if (verdict_ == Verdict::Unverified && (covered_ & (1U << image_index)) != 0U &&
        skips_ < kMaxSkips) {
        ++skips_;
        return false;
    }
    skips_ = 0;
    const std::uint32_t columns = region.width / kTile;
    const std::uint32_t rows = region.height / kTile;
    const std::uint32_t cells = columns * rows;
    if (cells == 0U) {
        return false;
    }
    // A different starting cell per probe, so successive probes look at different parts of the
    // window; the scan is bounded so a window covered by damage costs a few hundred tests at most.
    const std::uint32_t stride = coprime_stride(cells);
    const std::uint32_t start = (probes_ * 7919U + image_index * 104729U) % cells;
    const std::uint32_t scan = std::min(cells, 256U);
    std::array<rhi::Scissor, kTiles> tiles{};
    std::uint32_t found = 0;
    for (std::uint32_t k = 0; k < scan && found < kTiles; ++k) {
        const std::uint32_t cell =
            static_cast<std::uint32_t>((start + static_cast<std::uint64_t>(k) * stride) % cells);
        const rhi::Scissor tile{static_cast<std::int32_t>((cell % columns) * kTile),
                                static_cast<std::int32_t>((cell / columns) * kTile), kTile, kTile};
        const bool clean =
            std::none_of(changed.begin(), changed.end(),
                         [&tile](const rhi::Scissor& c) { return overlaps(c, tile); });
        if (clean) {
            tiles[found++] = tile;
        }
    }
    if (found == 0U || !ensure_resources(device, target.format())) {
        return false;
    }
    for (std::uint32_t t = 0; t < found; ++t) {
        const auto column = static_cast<std::int32_t>(t * kTile);
        commands.copy_target_region(image, tiles[t], *probe_, rhi::Offset2D{column, 0});
        commands.copy_target_region(target, tiles[t], *probe_,
                                    rhi::Offset2D{column, static_cast<std::int32_t>(kTile)});
    }
    commands.copy_target_to_buffer(*probe_, *buffer_);
    pending_ = true;
    pending_slot_ = slot;
    pending_image_ = image_index;
    pending_tiles_ = found;
    ++probes_;
    since_probe_ = 0;
    return true;
}

void RetentionCanary::complete(std::size_t slot) {
    if (!pending_ || slot != pending_slot_ || buffer_ == nullptr) {
        return;
    }
    pending_ = false;
    buffer_->read(pixels_.data(), pixels_.size());
    const std::size_t row_bytes = static_cast<std::size_t>(kTile) * kTiles * bytes_per_pixel_;
    const std::size_t tile_bytes = static_cast<std::size_t>(kTile) * bytes_per_pixel_;
    for (std::uint32_t t = 0; t < pending_tiles_; ++t) {
        for (std::uint32_t y = 0; y < kTile; ++y) {
            const std::size_t image_row = y * row_bytes + t * tile_bytes;
            const std::size_t target_row = (y + kTile) * row_bytes + t * tile_bytes;
            if (std::memcmp(pixels_.data() + image_row, pixels_.data() + target_row, tile_bytes) !=
                0) {
                verdict_ = Verdict::Failed;
                return;
            }
        }
    }
    if (verdict_ != Verdict::Unverified) {
        return;
    }
    covered_ |= 1U << pending_image_;
    ++passes_;
    const auto distinct = static_cast<std::uint32_t>(std::popcount(covered_));
    const std::uint32_t needed = std::clamp(image_count_, 1U, 2U);
    if ((passes_ >= kPassesToVerify && distinct >= needed) || passes_ >= kPassesSingleImage) {
        verdict_ = Verdict::Verified;
    }
}

} // namespace tessera::app::detail
