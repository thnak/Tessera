// SPDX-License-Identifier: MIT
//
// The bytes of a network source (issue #1303): what a platform provider reads an `https` URL
// through, so TLS, redirect and cleartext rules stay those of the app's `net` client and the
// platform's own HTTP stack is never used. `appfw::http_media_sources` implements it.

#pragma once

#include "tessera/ui/media/media_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace tessera::ui::media {

// Thread-safe. One per open session.
class MediaByteSource {
public:
    struct Info {
        std::uint64_t length = 0;
        std::string content_type; // empty when the server named none
    };
    using InfoResult = std::expected<Info, MediaError>;
    // The bytes at the asked offset: fewer than asked at the end of the source, empty past it.
    using ReadResult = std::expected<std::string, MediaError>;

    MediaByteSource() = default;
    virtual ~MediaByteSource() = default;
    MediaByteSource(const MediaByteSource&) = delete;
    MediaByteSource& operator=(const MediaByteSource&) = delete;

    // Each callback runs exactly once, on any thread, possibly inside the call. It must be short.
    virtual void open(std::function<void(InfoResult)> on_done) = 0;
    virtual void read(std::uint64_t offset, std::size_t size,
                      std::function<void(ReadResult)> on_done) = 0;
    // Every read in progress and every later one fails at once.
    virtual void cancel() = 0;
};

// Called on the UI thread.
using MediaByteSourceFactory =
    std::function<std::shared_ptr<MediaByteSource>(const std::string& url)>;

} // namespace tessera::ui::media
