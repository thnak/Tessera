// SPDX-License-Identifier: MIT
//
// `NetImageLoader`: the production `ui::paint::RemoteImageSource` for network `Image` sources
// (#1300; docs/design/network-images.md). It turns an `https://` URL into encoded image bytes
// without ever blocking the UI thread, and bounds what it keeps in memory and on disk.
//
//   * **Transport** is an `HttpService` (a `NetClient` over WinHTTP, libcurl or `FakeNet`), so TLS
//     validation, the redirect rules, the response cap and the per-attempt deadline are the net
//     module's (networking-v1 section 3). No cookie is sent (V1 has no cookie jar) and no
//     `Authorization` is added; every URL in a diagnostic goes through `redacted_url`.
//   * **Limits before decode.** The body is capped by `max_response_bytes`; the format is the
//     signature's (PNG, JPEG, WebP), never `Content-Type`'s; the declared dimensions are probed
//     against `ImageLimits` before anything is decoded. Decoding itself stays in the sink's
//     `ImageDecodeCache`, keyed by content hash and `DecodeTarget`, under its byte budget.
//   * **Disk cache** (optional): a `CacheStore` in the app's cache directory holding the encoded
//     bytes and the validators, keyed by URL, LRU under a byte and entry bound. A disk hit is
//     served at once (offline included) and revalidated with a conditional GET (`If-None-Match` /
//     `If-Modified-Since`): a `304` keeps the bytes, a `200` replaces them. `Cache-Control:
//     no-store` is never written and drops a previous entry. A full disk or a corrupt entry is a
//     counted diagnostic, never a failed image.
//   * **Memory**: encoded bytes of URLs with a lease are kept; URLs without one are kept up to
//     `max_memory_bytes` and evicted least recently used first (the disk still has them).
//   * **Dedup and cancellation**: one load per URL however many leases share it; the last release
//     of an unfinished load cancels it through its token (`NetClient::cancel` and the disk read's
//     token), so a node that leaves the tree stops its fetch.
//   * **Offline**: a miss fails fast with the transport's `NetErrorKind::offline`
//     (`RemoteImageFailure::offline`) and the sink falls through the source chain.
//
// Everything runs on the UI thread: completions arrive through the completion queue the client and
// the cache executor deliver on. Deterministic under `ManualClock`, `FakeNet`, `ManualIoExecutor`
// and `FakeFileSystem` (tests/unit/appfw_net_image_*_tests.cpp).

#pragma once

#include "tessera/appfw/http_service.hpp"
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/rendering/image/image_loader.hpp"
#include "tessera/ui/paint/remote_image.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

struct NetImageLoaderConfig {
    // The response-body cap handed to every request: an image larger than this is `too_large`
    // before any byte is decoded. Matches `ImageLimits::max_input_bytes` by default.
    std::size_t max_response_bytes = 8U * 1024U * 1024U;
    std::uint32_t timeout_ms = 30000;
    // Declared dimensions are checked against these before the bytes are accepted
    // (docs/design/resources.md section 2.1).
    rendering::image::ImageLimits limits{};
    // Encoded bytes kept in memory for URLs that no node currently holds.
    std::size_t max_memory_bytes = 16U * 1024U * 1024U;
    // Diagnostics ring size (redacted URLs); 0 keeps only the counters.
    std::size_t diagnostic_capacity = 16;
};

// The disk-cache defaults for a loader rooted at `cache_root` (the app's cache directory from the
// storage paths, AF7, so the OS may clear it): an `images` subdirectory, 64 MiB, 2048 entries,
// and an entry bound that admits a body at the default response cap plus its header.
[[nodiscard]] CacheConfig net_image_cache_config(std::string_view cache_root);

struct NetImageLoaderStats {
    std::uint64_t fetches = 0;       // unconditional GETs sent
    std::uint64_t revalidations = 0; // conditional GETs sent
    std::uint64_t not_modified = 0;  // 304 answers to a conditional GET
    std::uint64_t replaced = 0;      // 200 answers to a conditional GET (new bytes)
    std::uint64_t dedup_joins = 0;   // an acquire that joined a load already in flight
    std::uint64_t memory_hits = 0;   // an acquire served from memory
    std::uint64_t disk_hits = 0;
    std::uint64_t disk_misses = 0;
    std::uint64_t disk_corrupt = 0; // an entry that failed its checksum or the entry codec
    std::uint64_t disk_writes = 0;
    std::uint64_t disk_write_failures = 0; // full disk, I/O error, or an entry that cannot fit
    std::uint64_t no_store = 0;            // responses not written because of `no-store`
    std::uint64_t stale_served = 0;        // a revalidation failed and the disk bytes stayed
    std::uint64_t failures = 0;            // loads that ended `failed`
    std::uint64_t cancelled = 0;           // loads cancelled because their last lease was released
    std::uint64_t memory_evictions = 0;
    std::size_t memory_bytes = 0;
    std::size_t records = 0;
    std::size_t leases = 0;
};

struct NetImageDiagnostic {
    ui::paint::RemoteImageFailure failure = ui::paint::RemoteImageFailure::none;
    std::string url; // always `redacted_url`
};

class NetImageLoader final : public ui::paint::RemoteImageSource {
public:
    // `net` is borrowed and must outlive the loader. `disk` may be null (memory only); when set it
    // is borrowed too. Every binding made against this loader must be released before it dies,
    // which the scene does when its nodes are destroyed (destroy the scene first).
    NetImageLoader(NetImageLoaderConfig config, HttpService& net, CacheStore* disk = nullptr);
    ~NetImageLoader() override;

    NetImageLoader(const NetImageLoader&) = delete;
    NetImageLoader& operator=(const NetImageLoader&) = delete;

    [[nodiscard]] std::uint64_t acquire(std::string_view url,
                                        ui::paint::RemoteImageWaiter* waiter) override;
    void release(std::uint64_t lease) noexcept override;
    [[nodiscard]] ui::paint::RemoteImageView view(std::uint64_t lease) const override;

    [[nodiscard]] NetImageLoaderStats stats() const;
    [[nodiscard]] std::vector<NetImageDiagnostic> diagnostics() const;
    [[nodiscard]] const NetImageLoaderConfig& config() const noexcept;

    struct Impl;

private:
    std::shared_ptr<Impl> impl_;
};

} // namespace tessera::appfw
