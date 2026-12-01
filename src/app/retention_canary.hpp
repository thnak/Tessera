// SPDX-License-Identifier: MIT
//
// The ADR-083 retention canary. A damage-only composite is only correct if the presentation engine
// gives an acquired swapchain image back with the pixels the window last wrote into it. Vulkan does
// not promise that for every surface and driver, so the window verifies it before it trusts it: on
// a frame whose acquired image the window wrote earlier in this generation, a few tiles of the
// image that no frame changed since then are copied (before this frame's composite) next to the
// same tiles of the frame target, and the pair is read back once that frame has completed. The
// tiles must be byte-identical. kPassesToVerify probes on at least two different images (or
// kPassesSingleImage on one) must pass before the verdict is Verified: retention is a property of
// the driver and surface, and a present mode may never hand some image indices back. One mismatch
// makes it Failed, and the window then copies the whole target every frame. A verified canary keeps
// auditing at a low rate (one probe per kAuditInterval composites), which also catches a
// bookkeeping error in the damage lists: a stale tile outside every listed region fails it.
//
// Nothing here waits for the GPU (ADR-021): the readback is examined only after the frame's command
// list reports completion, which the window already polls before it reuses a frame slot. The probe
// target and buffer are allocated once, at the first probe, and dropped with the verdict.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

class RetentionCanary {
public:
    enum class Verdict : std::uint8_t { Unverified, Verified, Failed };

    static constexpr std::uint32_t kTile = 16;
    static constexpr std::uint32_t kTiles = 4;
    static constexpr std::uint32_t kAuditInterval = 64;
    static constexpr std::uint32_t kPassesToVerify = 4;
    // An image that already passed is skipped this many times while unverified; a present mode that
    // only ever hands one image back verifies after kPassesSingleImage passes on it.
    static constexpr std::uint32_t kMaxSkips = 8;
    static constexpr std::uint32_t kPassesSingleImage = 16;

    // A new device generation: the verdict, the resources and any pending probe are dropped.
    void reset();
    // A new swapchain generation of `image_count` images. A verdict already reached is kept (it is
    // a property of the driver and surface); an unverified canary starts its image coverage again.
    void reset_images(std::uint32_t image_count);

    [[nodiscard]] Verdict verdict() const {
        return verdict_;
    }
    // One composite happened (paces the audit probes of a verified canary).
    void tick() {
        since_probe_ += since_probe_ < kAuditInterval ? 1U : 0U;
    }
    // True when a probe may be recorded now: no probe is waiting for its frame, and the canary is
    // unverified, or verified and due for an audit.
    [[nodiscard]] bool ready() const {
        return !pending_ && (verdict_ == Verdict::Unverified ||
                             (verdict_ == Verdict::Verified && since_probe_ >= kAuditInterval));
    }
    [[nodiscard]] std::uint32_t probes() const {
        return probes_;
    }

    // Records a probe of the acquired `image` (index `image_index`, written by the window earlier
    // in this generation) against `target`, at up to kTiles tiles of the top-left `region` that
    // avoid every rectangle in `changed` (what the image misses, this frame's damage included).
    // Must be recorded before the frame writes the image. `slot` is the frame slot the command list
    // will occupy. False when no tile fits; a refused allocation fails the canary.
    bool record(rhi::Device& device, rhi::CommandList& commands, const rhi::RenderTarget& image,
                const rhi::RenderTarget& target, std::span<const rhi::Scissor> changed,
                rhi::Extent2D region, std::uint32_t image_index, std::size_t slot);

    // The frame in `slot` completed on the GPU: examines its probe, if it carried one.
    void complete(std::size_t slot);

private:
    bool ensure_resources(rhi::Device& device, rhi::TextureFormat format);

    Verdict verdict_ = Verdict::Unverified;
    std::uint32_t image_count_ = 0;
    std::uint32_t covered_ = 0; // bit per image index that passed a probe
    std::uint32_t passes_ = 0;
    std::uint32_t skips_ = 0; // unverified: frames an already covered image waited for another
    std::uint32_t probes_ = 0;
    std::uint32_t since_probe_ = 0;
    bool pending_ = false;
    std::size_t pending_slot_ = 0;
    std::uint32_t pending_image_ = 0;
    std::uint32_t pending_tiles_ = 0;
    std::uint32_t bytes_per_pixel_ = 4;
    std::unique_ptr<rhi::RenderTarget> probe_;
    std::unique_ptr<rhi::Buffer> buffer_;
    std::vector<std::uint8_t> pixels_;
};

} // namespace tessera::app::detail
