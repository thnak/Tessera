// SPDX-License-Identifier: MIT
//
// GPU conversion of a frame to an RGBA8 texture (issue #1836, docs/design/gpu/frame-conversion.md):
// grey, Bayer, packed RGB, NV12 and YUY2. The CPU copies the source bytes into a storage buffer
// once and never touches a pixel; a compute pass demosaics, applies levels and the display table,
// and copies the result to the texture in the same command list.
//
// An image larger than one storage buffer binding is converted in horizontal bands.

#pragma once

#include "tessera/frames/image.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>

namespace tessera::frames {

inline constexpr std::size_t kDisplayLutEntries = 4096;
// One RGBA8 word per entry, red in the low byte. A channel reads its own byte of the entry its
// windowed value selects.
using DisplayLut = std::array<std::uint32_t, kDisplayLutEntries>;

// In raw sample codes; `low` shows black and `high` white.
struct LevelWindow {
    std::uint16_t low = 0;
    std::uint16_t high = 0;
};

// How grey and Bayer samples are shown. Without a window the source's black and white levels
// apply. Colour formats take neither.
struct DisplaySettings {
    std::optional<LevelWindow> window;
    std::shared_ptr<const DisplayLut> lut;

    [[nodiscard]] bool is_default() const noexcept {
        return !window && lut == nullptr;
    }
};

enum class ConvertSupport : std::uint8_t {
    Supported,
    NoCompute,           // no compute or no buffer-to-texture copy
    NoKernel,            // this backend has no conversion shader
    BadImage,            // dimensions, stride, depth or levels that describe no image
    UnsupportedColor,    // HDR transfer functions
    UnsupportedSettings, // a window or table on a colour format, or an empty window
    TooLarge,            // one row does not fit a storage binding
};

// The smallest `maxStorageBufferRange` a Vulkan device may report.
inline constexpr std::size_t kMaxStorageBinding = std::size_t{1} << 27;

// The capability query: what `prepare` would answer, without allocating.
[[nodiscard]] ConvertSupport conversion_support(const rendering::rhi::Device& device,
                                                const ImageDesc& desc,
                                                const DisplaySettings& settings = {},
                                                std::size_t max_band_bytes = kMaxStorageBinding);

struct ConvertStats {
    std::uint64_t frames = 0;           // conversions recorded
    std::uint64_t dispatches = 0;       // one per band per frame
    std::uint64_t cpu_bytes_copied = 0; // source bytes, as they are; no converted pixel
};

// One conversion at a time: `write`, then `record`, and no new `write` until that submission
// completes. Frames in flight take one converter each.
class FrameConverter {
public:
    explicit FrameConverter(rendering::rhi::Device& device,
                            std::size_t max_band_bytes = kMaxStorageBinding);
    ~FrameConverter();
    FrameConverter(const FrameConverter&) = delete;
    FrameConverter& operator=(const FrameConverter&) = delete;

    // Sizes the buffers and pipelines for `desc`; nothing is allocated while the shape repeats.
    // Throws what the device throws when an allocation fails.
    [[nodiscard]] ConvertSupport prepare(const ImageDesc& desc,
                                         const DisplaySettings& settings = {});
    // What `prepare` would hold for this image, for a memory budget.
    [[nodiscard]] std::size_t planned_bytes(const ImageDesc& desc) const noexcept;
    [[nodiscard]] std::size_t device_bytes() const noexcept;

    // Copies the source bytes, on any thread. False when the image is not the prepared shape.
    bool write(const ImageHandle& frame);
    // Records the conversion into `destination`, an R8G8B8A8Unorm texture of the image's size,
    // outside a render pass. The texture ends ready to sample.
    void record(rendering::rhi::CommandList& commands, rendering::rhi::Texture& destination);
    // The same work as a frame-graph compute pass writing `resource`, bound to `destination`.
    // Both must outlive the recording of the graph.
    [[nodiscard]] std::expected<rendering::frame_graph::PassId,
                                rendering::frame_graph::FrameGraphError>
    add_pass(rendering::frame_graph::FrameGraph& graph, rendering::frame_graph::ResourceId resource,
             rendering::rhi::Texture& destination);

    [[nodiscard]] ConvertStats stats() const noexcept;

private:
    struct Core;
    std::unique_ptr<Core> core_;
};

} // namespace tessera::frames
