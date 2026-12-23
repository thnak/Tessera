// SPDX-License-Identifier: MIT
//
// Frame handles (docs/design/frame-handles.md, ADR-102): `ImagePool` owns a fixed number of CPU
// frame slots, `ImageWriter` fills one, and `ImageHandle` is the refcounted, immutable name of the
// published pixels. After construction nothing allocates: publishing, copying and releasing a
// handle are atomics only. A slot can also borrow memory the producer owns (a camera SDK buffer),
// which then costs no copy until the upload.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace tessera::frames {

enum class PixelFormat : std::uint8_t {
    Gray8,
    Gray16,
    Rgba8,
    Bgra8,
    Rgb8,
};

[[nodiscard]] constexpr std::size_t bytes_per_pixel(PixelFormat format) noexcept {
    switch (format) {
    case PixelFormat::Gray8:
        return 1;
    case PixelFormat::Gray16:
        return 2;
    case PixelFormat::Rgb8:
        return 3;
    case PixelFormat::Rgba8:
    case PixelFormat::Bgra8:
        return 4;
    }
    return 4;
}

struct ImageDesc {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t stride = 0; // bytes between two rows; 0 = tightly packed
    PixelFormat format = PixelFormat::Rgba8;

    [[nodiscard]] std::size_t row_bytes() const noexcept {
        return static_cast<std::size_t>(width) * bytes_per_pixel(format);
    }
    [[nodiscard]] std::size_t pitch() const noexcept {
        return stride != 0 ? stride : row_bytes();
    }
    // Bytes from the first texel to the last one (the last row carries no padding).
    [[nodiscard]] std::size_t byte_size() const noexcept {
        return height == 0 ? 0 : pitch() * (height - 1U) + row_bytes();
    }
};

struct ImageMeta {
    std::uint64_t sequence = 0;
    double source_time_s = 0.0; // the producer's clock; latency is measured against it
    std::uint32_t rotation = 0; // degrees clockwise, multiples of 90
};

// Called when the last reference to borrowed memory drops, on whichever thread dropped it.
using ReleaseBorrowed = void (*)(void* context) noexcept;

namespace detail {

struct ImagePoolCore;

struct ImageSlot {
    std::atomic<std::uint32_t> refs{0};
    std::atomic<bool> claimed{false};
    ImageDesc desc;
    ImageMeta meta;
    const std::uint8_t* pixels = nullptr;
    std::uint8_t* storage = nullptr;
    ReleaseBorrowed release = nullptr;
    void* release_context = nullptr;
    // Set while the slot is claimed, so a handle keeps the storage alive past its pool.
    std::shared_ptr<ImagePoolCore> owner;
};

void add_ref(ImageSlot* slot) noexcept;
void drop_ref(ImageSlot* slot) noexcept;

} // namespace detail

// A counted reference to published pixels. Copy is one atomic increment.
class ImageHandle {
public:
    ImageHandle() noexcept = default;
    ImageHandle(const ImageHandle& other) noexcept
        : slot_(other.slot_) {
        detail::add_ref(slot_);
    }
    ImageHandle(ImageHandle&& other) noexcept
        : slot_(std::exchange(other.slot_, nullptr)) {}
    ImageHandle& operator=(ImageHandle other) noexcept {
        std::swap(slot_, other.slot_);
        return *this;
    }
    ~ImageHandle() {
        detail::drop_ref(slot_);
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return slot_ != nullptr;
    }
    // All three require a non-empty handle.
    [[nodiscard]] const ImageDesc& desc() const noexcept {
        return slot_->desc;
    }
    [[nodiscard]] const ImageMeta& meta() const noexcept {
        return slot_->meta;
    }
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return {slot_->pixels, slot_->desc.byte_size()};
    }
    [[nodiscard]] std::uint32_t use_count() const noexcept {
        return slot_ == nullptr ? 0U : slot_->refs.load(std::memory_order_acquire);
    }
    void reset() noexcept {
        detail::drop_ref(std::exchange(slot_, nullptr));
    }

    // For single-atomic handoff slots (`FrameMailbox`): `detach` gives the reference away as a raw
    // pointer and `adopt` takes it back. Each detached pointer is adopted exactly once.
    [[nodiscard]] detail::ImageSlot* detach() noexcept {
        return std::exchange(slot_, nullptr);
    }
    [[nodiscard]] static ImageHandle adopt(detail::ImageSlot* slot) noexcept {
        ImageHandle handle;
        handle.slot_ = slot;
        return handle;
    }

private:
    detail::ImageSlot* slot_ = nullptr;
};

// The one writable view of a claimed slot. `publish()` freezes it into a handle; dropping the
// writer instead returns the slot.
class ImageWriter {
public:
    explicit ImageWriter(ImageHandle handle, std::span<std::uint8_t> pixels) noexcept
        : handle_(std::move(handle)),
          pixels_(pixels) {}
    ImageWriter(ImageWriter&&) noexcept = default;
    ImageWriter& operator=(ImageWriter&&) noexcept = default;
    ImageWriter(const ImageWriter&) = delete;
    ImageWriter& operator=(const ImageWriter&) = delete;

    [[nodiscard]] std::span<std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] ImageHandle publish() && noexcept {
        pixels_ = {};
        return std::move(handle_);
    }

private:
    ImageHandle handle_;
    std::span<std::uint8_t> pixels_;
};

// Bounded pool. `max_bytes` of 0 makes a borrow-only pool. Any thread may acquire and release.
class ImagePool {
public:
    ImagePool(std::size_t slots, std::size_t max_bytes);
    ImagePool(const ImagePool&) = delete;
    ImagePool& operator=(const ImagePool&) = delete;
    ~ImagePool();

    // Empty when every slot is held (the producer drops the frame) or the image does not fit.
    [[nodiscard]] std::optional<ImageWriter> acquire(const ImageDesc& desc, const ImageMeta& meta);
    // Wraps producer memory without copying. An empty handle (no free slot, bad description)
    // leaves the memory with the caller: `release` is not called.
    [[nodiscard]] ImageHandle borrow(const ImageDesc& desc, const ImageMeta& meta,
                                     const std::uint8_t* pixels, ReleaseBorrowed release,
                                     void* context);

    [[nodiscard]] std::size_t capacity() const noexcept;
    [[nodiscard]] std::size_t outstanding() const noexcept;

private:
    std::shared_ptr<detail::ImagePoolCore> core_;
};

} // namespace tessera::frames
