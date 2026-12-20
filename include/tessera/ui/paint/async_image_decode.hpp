// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_loader.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

// Off-thread raster-image decode for paint sinks (issue #1859, ADR-147 decision 4). A paint pass
// that misses the decode cache submits the encoded bytes to an `IoTaskExecutor` instead of decoding
// on the UI thread; the frame paints the draw's placeholder, and the completion (delivered on the
// thread that drains the executor's `CompletionQueue`, i.e. the UI thread) stores the decode in the
// cache and wakes one frame so the image is drawn next time.
//
// Bounds and lifetime (ADR-021/ADR-147):
// - At most `Config::max_pending` decodes are queued or running; a request past the bound is
//   `rejected` and the frame keeps its placeholder, so a paint loop can never grow the queue.
// - Bytes are copied into the request (the caller's span may be a network view valid only until the
//   next completion drain); the copy is not repeated while the request is pending (deduplicated by
//   content hash and decode target) or after a deterministic failure (bounded negative cache).
// - The executor's own capacity bound is also honoured: a refused post is a `rejected` request.
// - `cancel()` (called by the destructor) cancels in-flight and queued work through a
//   `CancellationToken`; a decode still running stops at the decoder's next token check. A
//   completion that arrives after the decoder was destroyed locks a weak state and does nothing,
//   so it never touches a destroyed sink, cache or wake callback.
//
// Everything except the worker body runs on the UI thread. `ImageDecodeCache` stays
// single-threaded: the worker returns a `DecodedImage`, and only the completion inserts it.

namespace tessera::ui::paint {

enum class ImageDecodeState : std::uint8_t {
    ready = 0, // the decode is in `ImageDecodeResult::image` (and the cache)
    pending,   // queued or running; paint the placeholder and request again next frame
    failed,    // the bytes do not decode; the paint pass reports its onError outcome
    rejected,  // the pending bound or the executor refused the request; retry later
};

struct ImageDecodeResult {
    ImageDecodeState state = ImageDecodeState::pending;
    std::shared_ptr<const rendering::image::DecodedImage> image;                  // `ready` only
    rendering::image::ImageError error = rendering::image::ImageError::malformed; // `failed` only
};

class AsyncImageDecoder {
public:
    struct Config {
        // Decodes queued or running at once. A request past it is `rejected`, never queued.
        std::size_t max_pending = 4;
        // Deterministic failures remembered so a repaint does not decode the same bytes again.
        std::size_t max_failures = 64;
    };

    struct Stats {
        std::uint64_t submitted = 0; // requests handed to the executor
        std::uint64_t decoded = 0;   // decodes stored in the cache
        std::uint64_t failed = 0;    // decodes that ended in an `ImageError`
        std::uint64_t cancelled = 0; // pending requests dropped by `cancel()`
        std::uint64_t rejected = 0;  // requests refused by the bound or the executor
        std::uint64_t hits = 0;      // requests answered from the decode cache
        std::uint64_t pending = 0;   // queued or running right now
    };

    // `executor` and `cache` are borrowed and must outlive this decoder. `wake` is invoked on the
    // completion thread after a decode lands or fails (the host requests a frame; it must not
    // throw), and may be empty.
    AsyncImageDecoder(runtime::IoTaskExecutor& executor, rendering::image::ImageDecodeCache& cache,
                      Config config, std::function<void()> wake = {});
    ~AsyncImageDecoder();

    AsyncImageDecoder(const AsyncImageDecoder&) = delete;
    AsyncImageDecoder& operator=(const AsyncImageDecoder&) = delete;
    AsyncImageDecoder(AsyncImageDecoder&&) = delete;
    AsyncImageDecoder& operator=(AsyncImageDecoder&&) = delete;

    // Answers this frame from the cache, an in-flight request or a remembered failure, otherwise it
    // copies the bytes and posts one decode. On a miss it also asks the optional decoded-image disk
    // tier to load the key (never waits for it). Runs on the UI thread; never decodes inline.
    // `disk_policy` refuses persistence for a `no-store`/app-sensitive image.
    [[nodiscard]] ImageDecodeResult request(std::span<const std::uint8_t> bytes,
                                            rendering::image::ImageLimits limits = {},
                                            rendering::image::DecodeTarget target = {},
                                            rendering::image::DecodeDiskPolicy disk_policy = {});

    // Cancels queued and running decodes and refuses later requests (window teardown). Idempotent.
    // Completions that arrive afterwards find no pending request and do nothing.
    void cancel() noexcept;

    [[nodiscard]] Stats stats() const;

    struct State;

private:
    std::shared_ptr<State> state_;
};

} // namespace tessera::ui::paint
