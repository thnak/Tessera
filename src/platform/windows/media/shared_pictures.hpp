// SPDX-License-Identifier: MIT
//
// The shared NV12 textures a session lends to the renderer
// (docs/design/media-engine/runtime.md section 5). Decode thread only.
//
// A decoder writes into its own texture array, which cannot be shared, so each picture is copied
// once on the GPU, without its padding. Every slot has its own shared fence.

#pragma once

#include "decode_device.hpp"
#include "tessera/ui/media/media_frame.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <mfobjects.h>
#include <optional>

namespace tessera::platform::windows {

// Where the picture is in a decoded sample, and what its numbers mean.
struct PictureLayout {
    std::uint32_t coded_width = 0;
    std::uint32_t coded_height = 0;
    std::uint32_t left = 0; // even
    std::uint32_t top = 0;  // even
    std::uint32_t visible_width = 0;
    std::uint32_t visible_height = 0;
    std::int32_t stride = 0; // of a sample in system memory without a pitch of its own
    rendering::rhi::YuvColorInfo color;
    rendering::gpu::QuarterTurn turn = rendering::gpu::QuarterTurn::None;

    [[nodiscard]] rendering::rhi::Extent2D texture_extent() const noexcept {
        return {(visible_width + 1) & ~1U, (visible_height + 1) & ~1U};
    }
};

class SharedPictures {
public:
    // The queue, the picture on screen, the one before it that the GPU still samples and the one
    // being written. Textures are made when they are needed.
    static constexpr std::uint32_t kSlots = 8;

    // `id` names the pool to the renderer and must be new each time.
    SharedPictures(std::shared_ptr<DecodeDevice> device, std::uint64_t id,
                   const PictureLayout& layout)
        : device_(std::move(device)),
          id_(id),
          layout_(layout) {}

    [[nodiscard]] std::uint64_t id() const noexcept {
        return id_;
    }
    // A slot can be written now, or as soon as the GPU has finished with it.
    [[nodiscard]] bool has_room() const noexcept;
    [[nodiscard]] bool all_returned() const noexcept;
    void take_back(const ui::media::ReleasedFrame& frame) noexcept;

    // Copies the picture of `sample` into a free slot and queues its fence signal, so the frame may
    // be published when this returns. Fails with `ERROR_TIMEOUT` when the renderer never finished
    // with any slot (its device was lost); the pool is then of no more use.
    [[nodiscard]] HRESULT write(IMFSample& sample, ui::media::VideoFrame& frame);

private:
    enum class SlotState : std::uint8_t { Unmade, Free, Lent };
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11Fence> fence;
        UniqueHandle texture_handle;
        UniqueHandle fence_handle;
        std::uint64_t value = 0; // the last value anyone signals
        SlotState state = SlotState::Unmade;
    };

    [[nodiscard]] HRESULT make(Slot& slot) const;
    [[nodiscard]] HRESULT acquire(std::uint32_t& index);
    [[nodiscard]] HRESULT copy_from_gpu(IMFDXGIBuffer& buffer, ID3D11Texture2D& target) const;
    [[nodiscard]] HRESULT copy_from_memory(IMFMediaBuffer& buffer, ID3D11Texture2D& target);
    [[nodiscard]] HRESULT upload(const std::uint8_t* first_row, std::ptrdiff_t pitch,
                                 std::size_t size, ID3D11Texture2D& target);

    std::shared_ptr<DecodeDevice> device_;
    std::uint64_t id_;
    PictureLayout layout_;
    std::array<Slot, kSlots> slots_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_; // only for a decoder without the GPU
};

} // namespace tessera::platform::windows
