// SPDX-License-Identifier: MIT
//
// Progressive media over the app's HTTP service (issue #1303, docs/design/media-engine/windows.md):
// a `ui::media::MediaByteSource` that reads an `https` URL in blocks with `Range` requests, keeps a
// bounded number of them and reads ahead. TLS, redirects, cleartext and the size cap stay the
// service's, so media follows the same rules as every other request (networking-v1).
//
//   appfw::NetClient net(...);
//   app::PlatformMedia media(window, {.open_url = appfw::http_media_sources(net, completions)});
//
// Threads. A decode thread asks for bytes. Every request is submitted from `completions`, the queue
// the service answers on: the UI thread. The service and the queue must outlive the media service.

#pragma once

#include "tessera/ui/media/media_byte_source.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::runtime {
class CompletionQueue;
} // namespace tessera::runtime

namespace tessera::appfw {

class HttpService;

struct HttpMediaOptions {
    std::size_t block_bytes = 512 * 1024;
    // Blocks kept, and requested past the last read. A block a read waits for is always kept.
    std::size_t max_blocks = 12;
    std::size_t read_ahead_blocks = 3;
    std::uint32_t timeout_ms = 30000;
    // Extra attempts for one block after a timeout, a dropped connection or a 5xx answer.
    std::uint32_t retries = 2;
    // A server without `Range` support answers with the whole file; it is played from memory up to
    // this size and refused above it.
    std::size_t max_whole_bytes = 16 * 1024 * 1024;
};

[[nodiscard]] ui::media::MediaByteSourceFactory
http_media_sources(HttpService& http, runtime::CompletionQueue& completions,
                   HttpMediaOptions options = {});

} // namespace tessera::appfw
