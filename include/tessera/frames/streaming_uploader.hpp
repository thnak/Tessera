// SPDX-License-Identifier: MIT
//
// The CPU upload path for frames: a ring of reused staging buffers, each copied into a texture by
// an asynchronous submission. Nothing here waits for the GPU - a slot comes back when
// `is_complete()` says so - and a full ring refuses the frame instead of growing.
//
// The row copy into staging is the expensive step (hundreds of MB per frame), so it can run on a
// worker: give `UploadConfig::dispatch`. That needs a backend whose `Buffer::write` on a staging
// buffer is callable from another thread (Vulkan's persistent mapping, the null backend); leave
// `dispatch` empty elsewhere and the copy runs inside `begin`.
//
// Every call below is the UI thread's. A staging buffer and a command list are created on the UI
// thread only, and only a command list is created per frame.

#pragma once

#include "tessera/frames/frame_converter.hpp"
#include "tessera/frames/image.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace tessera::frames {

struct UploadConfig {
    std::uint32_t slots = 2;                         // each holds one whole frame of staging memory
    std::size_t max_staging_bytes = 0;               // all slots together; 0 = unbounded
    DisplaySettings display;                         // grey and Bayer window and table
    std::size_t max_band_bytes = kMaxStorageBinding; // per conversion buffer
    // Runs `job(argument)` off the UI thread; false means it could not be queued and the copy
    // runs inline. The owner drains that executor before it destroys the device.
    bool (*dispatch)(void* context, void (*job)(void*) noexcept, void* argument) = nullptr;
    void* dispatch_context = nullptr;
    // A worker copy finished: signal the UI to call `submit`. Called on the worker.
    void (*filled)(void* context) noexcept = nullptr;
    void* filled_context = nullptr;
};

enum class UploadStatus : std::uint8_t {
    Started,
    Busy,        // every slot is filling or in flight
    Unsupported, // no device path for the format, or the texture does not match the image
    OverBudget,
    Failed, // allocation or device failure
};

struct UploadStats {
    std::uint64_t frames = 0; // submitted to the queue
    std::uint64_t bytes = 0;
    std::uint64_t refused_busy = 0;
    std::uint64_t failed = 0;
    std::uint32_t queue_depth = 0; // slots filling, filled or in flight
    std::size_t staging_bytes = 0;
    double last_latency_s = 0.0; // source time to the poll that saw the copy complete
    double max_latency_s = 0.0;
};

// The texture format that holds `format` byte for byte, if there is one.
[[nodiscard]] std::optional<rendering::rhi::TextureFormat> upload_format(PixelFormat format);

// The texture `begin` fills for this image: the byte-for-byte one, or RGBA8 through the GPU
// conversion stage for the other formats and for grey with a window or table. Empty when the
// device cannot (`conversion_support` says why).
[[nodiscard]] std::optional<rendering::rhi::TextureFormat>
destination_format(const rendering::rhi::Device& device, const ImageDesc& desc,
                   const UploadConfig& config);

class StreamingUploader {
public:
    StreamingUploader(rendering::rhi::Device& device, UploadConfig config = {});
    // Call once `idle()`; otherwise it waits (bounded) for the submissions still reading staging.
    ~StreamingUploader();
    StreamingUploader(const StreamingUploader&) = delete;
    StreamingUploader& operator=(const StreamingUploader&) = delete;

    // Takes a free slot and starts copying `frame` into it, dropping the reference once copied.
    // `destination` must stay alive until `idle()`.
    [[nodiscard]] UploadStatus begin(ImageHandle frame, rendering::rhi::Texture& destination);
    // Submits every filled slot, oldest first; returns how many textures were updated.
    std::uint32_t submit();
    // Frees the slots the GPU has finished with.
    void poll(double now_s);

    [[nodiscard]] bool has_free_slot() const noexcept;
    [[nodiscard]] bool idle() const noexcept;
    [[nodiscard]] UploadStats stats() const noexcept;
    // Metadata of the newest submitted frame.
    [[nodiscard]] const ImageMeta& submitted_meta() const noexcept;

private:
    struct Core;
    std::shared_ptr<Core> core_;
};

} // namespace tessera::frames
