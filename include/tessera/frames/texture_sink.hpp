// SPDX-License-Identifier: MIT
//
// The surface sink (docs/design/frame-handles.md path 1): a mailbox on a `FrameSource`, the
// streaming uploader and the texture the surface's renderer draws. The UI thread calls `pump` when
// the source or a worker woke it, and again on later ticks while `busy()`; a sink with nothing
// new does no GPU work, so a still picture idles.

#pragma once

#include "tessera/frames/frame_source.hpp"
#include "tessera/frames/streaming_uploader.hpp"

#include <memory>

namespace tessera::frames {

struct TextureSinkConfig {
    DropPolicy drop = DropPolicy::LatestWins;
    FrameMailbox::Wake wake = nullptr; // a frame arrived; called on the producer's thread
    void* wake_context = nullptr;
    UploadConfig upload;
    rendering::rhi::Filter filter = rendering::rhi::Filter::Linear;
};

struct TextureSinkStats {
    UploadStats upload;
    std::uint64_t received = 0;
    std::uint64_t dropped = 0; // replaced or refused before upload
    std::uint64_t refused = 0; // no upload format, too large, over budget or failed
    double last_present_latency_s = 0.0;
};

class TextureSink {
public:
    TextureSink(rendering::rhi::Device& device, FrameSource& source, TextureSinkConfig config = {});
    ~TextureSink();
    TextureSink(const TextureSink&) = delete;
    TextureSink& operator=(const TextureSink&) = delete;

    // Moves the newest frame towards the texture without waiting. True when the texture's content
    // changed, which is when the surface should redraw.
    bool pump(double now_s);
    // Null before the first frame. A size or format change replaces the texture; the previous one
    // lives until the next change, so a draw already submitted keeps a valid texture.
    [[nodiscard]] const rendering::rhi::Texture* texture() const noexcept {
        return texture_.get();
    }
    // The surface presented the current texture.
    void presented(double now_s) noexcept;
    // Work is still pending: tick again, and destroy the sink or the device only once false.
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] TextureSinkStats stats() const noexcept;

private:
    [[nodiscard]] bool fits(const ImageDesc& desc,
                            rendering::rhi::TextureFormat format) const noexcept;
    void start_upload();

    rendering::rhi::Device* device_;
    FrameSource* source_;
    rendering::rhi::Filter filter_;
    UploadConfig upload_;
    std::unique_ptr<rendering::rhi::Texture> texture_;
    std::unique_ptr<rendering::rhi::Texture> previous_;
    StreamingUploader uploader_;
    FrameMailbox mailbox_;
    ImageHandle held_; // taken from the mailbox, waiting for a slot
    std::uint64_t superseded_ = 0;
    std::uint64_t refused_ = 0;
    bool unpresented_ = false;
    double present_latency_s_ = 0.0;
};

} // namespace tessera::frames
