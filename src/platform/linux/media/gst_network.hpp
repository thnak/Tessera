// SPDX-License-Identifier: MIT
//
// A network source behind an `appsrc` in random-access mode: the demuxer pulls the ranges it
// needs through the app's `MediaByteSource`, so TLS and redirect rules stay the app's network
// client's and GStreamer's own HTTP stack is never used.

#pragma once

#include "gst_api.hpp"
#include "tessera/ui/media/media_byte_source.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

namespace tessera::platform::gstreamer {

class NetworkFeed {
public:
    // Blocks until the server answered. Decode thread only, like the rest but `error`.
    [[nodiscard]] static std::expected<std::unique_ptr<NetworkFeed>, ui::media::MediaError>
    open(std::shared_ptr<ui::media::MediaByteSource> bytes);

    // Serves `source`, which must be torn down before this object.
    void connect(const GstApi& api, GstAppSrc* source);
    // The first failed read.
    [[nodiscard]] std::optional<ui::media::MediaError> error() const;

private:
    NetworkFeed(std::shared_ptr<ui::media::MediaByteSource> bytes, std::uint64_t length)
        : bytes_(std::move(bytes)),
          length_(length) {}
    // On a streaming thread: one buffer of the bytes at `offset_`.
    void push(GstAppSrc* source, std::size_t wanted);

    std::shared_ptr<ui::media::MediaByteSource> bytes_;
    const std::uint64_t length_;
    const GstApi* api_ = nullptr;
    mutable std::mutex mutex_;
    std::uint64_t offset_ = 0;
    std::optional<ui::media::MediaError> error_;
};

} // namespace tessera::platform::gstreamer
