// SPDX-License-Identifier: MIT
//
// Frame handles (docs/design/frame-handles.md, ADR-102): `ImagePool` owns a fixed number of CPU
// frame slots, `ImageWriter` fills one, and `ImageHandle` is the refcounted, immutable name of the
// published pixels. After construction nothing allocates: publishing, copying and releasing a
// handle are atomics only. A slot can also borrow memory the producer owns (a camera SDK buffer),
// which then costs no copy until the upload.

#pragma once

#include "tessera/frames/sensor.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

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
    Bgr8,
    Bayer8,
    Bayer16, // any Bayer depth above 8, see SensorInfo::bit_depth
    Nv12,    // the luma plane, then the interleaved half-resolution Cb/Cr plane at the same pitch
    Yuy2,    // Y0 Cb Y1 Cr
};

[[nodiscard]] constexpr bool is_bayer(PixelFormat format) noexcept {
    return format == PixelFormat::Bayer8 || format == PixelFormat::Bayer16;
}

// Grey and Bayer: the formats levels and the display table apply to.
[[nodiscard]] constexpr bool is_sensor_format(PixelFormat format) noexcept {
    return is_bayer(format) || format == PixelFormat::Gray8 || format == PixelFormat::Gray16;
}

// Bytes per pixel of one row of the first plane. A packed row is narrower, see
// ImageDesc::row_bytes.
[[nodiscard]] constexpr std::size_t bytes_per_pixel(PixelFormat format) noexcept {
    switch (format) {
    case PixelFormat::Gray8:
    case PixelFormat::Bayer8:
    case PixelFormat::Nv12:
        return 1;
    case PixelFormat::Gray16:
    case PixelFormat::Bayer16:
    case PixelFormat::Yuy2:
        return 2;
    case PixelFormat::Rgb8:
    case PixelFormat::Bgr8:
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
    SensorInfo sensor{};                  // grey and Bayer only
    rendering::rhi::YuvColorInfo color{}; // NV12 and YUY2 only

    // Significant bits of a grey or Bayer sample.
    [[nodiscard]] std::uint32_t bit_depth() const noexcept {
        if (sensor.bit_depth != 0) {
            return sensor.bit_depth;
        }
        return static_cast<std::uint32_t>(bytes_per_pixel(format)) * 8U;
    }
    [[nodiscard]] std::size_t row_bytes() const noexcept {
        if (sensor.packing == SamplePacking::Packed && is_sensor_format(format)) {
            return (static_cast<std::size_t>(width) * bit_depth() + 7U) / 8U;
        }
        return static_cast<std::size_t>(width) * bytes_per_pixel(format);
    }
    [[nodiscard]] std::size_t pitch() const noexcept {
        return stride != 0 ? stride : row_bytes();
    }
    // Rows of all planes.
    [[nodiscard]] std::size_t row_count() const noexcept {
        return format == PixelFormat::Nv12 ? static_cast<std::size_t>(height) + height / 2U
                                           : height;
    }
    // Bytes from the first texel to the last one (the last row carries no padding).
    [[nodiscard]] std::size_t byte_size() const noexcept {
        return height == 0 ? 0 : pitch() * (row_count() - 1U) + row_bytes();
    }
    // The rows above are addressable: dimensions, stride, the even sizes of subsampled chroma and
    // a depth the sample word can hold. Whether a device converts it is `conversion_support`.
    [[nodiscard]] bool valid() const noexcept {
        if (width == 0 || height == 0 || (stride != 0 && stride < row_bytes())) {
            return false;
        }
        if (format == PixelFormat::Nv12 && (width % 2U != 0 || height % 2U != 0)) {
            return false;
        }
        if (format == PixelFormat::Yuy2 && width % 2U != 0) {
            return false;
        }
        if (!is_sensor_format(format)) {
            return true;
        }
        const std::uint32_t word = static_cast<std::uint32_t>(bytes_per_pixel(format)) * 8U;
        if (sensor.packing == SamplePacking::Packed) {
            return word == 16U && (bit_depth() == 10U || bit_depth() == 12U);
        }
        return bit_depth() >= 8U && bit_depth() <= word;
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
