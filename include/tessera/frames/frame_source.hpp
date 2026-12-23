// SPDX-License-Identifier: MIT
//
// `FrameSource`: one producer of `ImageHandle`, many sinks, one drop policy per sink
// (docs/design/frame-handles.md). A slow sink only ever loses its own frames: `publish` hands each
// sink a reference and returns, so a display never back-pressures the camera.

#pragma once

#include "tessera/frames/image.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace tessera::frames {

enum class DropPolicy : std::uint8_t {
    LatestWins, // a new frame replaces the one not yet taken
    KeepOldest, // the new frame is dropped while one is waiting
};

// A one-frame handoff slot: any number of writers, any reader, one atomic each way.
class FrameMailbox {
public:
    // Called on the writer's thread when the slot goes from empty to full, so a UI that was
    // already told is not told again. It must only signal (post a completion, set a flag).
    using Wake = void (*)(void* context) noexcept;

    explicit FrameMailbox(DropPolicy policy = DropPolicy::LatestWins, Wake wake = nullptr,
                          void* wake_context = nullptr) noexcept
        : policy_(policy),
          wake_(wake),
          wake_context_(wake_context) {}
    FrameMailbox(const FrameMailbox&) = delete;
    FrameMailbox& operator=(const FrameMailbox&) = delete;
    ~FrameMailbox() {
        (void)take();
    }

    void offer(ImageHandle frame) noexcept;
    [[nodiscard]] ImageHandle take() noexcept {
        return ImageHandle::adopt(pending_.exchange(nullptr, std::memory_order_acq_rel));
    }
    [[nodiscard]] bool pending() const noexcept {
        return pending_.load(std::memory_order_acquire) != nullptr;
    }
    [[nodiscard]] std::uint64_t offered() const noexcept {
        return offered_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t dropped() const noexcept {
        return dropped_.load(std::memory_order_relaxed);
    }

private:
    std::atomic<detail::ImageSlot*> pending_{nullptr};
    std::atomic<std::uint64_t> offered_{0};
    std::atomic<std::uint64_t> dropped_{0};
    DropPolicy policy_;
    Wake wake_;
    void* wake_context_;
};

// `subscribe`/`unsubscribe`/`pause`/`resume` and `publish` may come from different threads. After
// `unsubscribe` returns, the source no longer touches the mailbox.
class FrameSource {
public:
    static constexpr std::size_t kMaxSinks = 8;

    // False when the mailbox is already subscribed or every place is taken.
    [[nodiscard]] bool subscribe(FrameMailbox& sink);
    void unsubscribe(FrameMailbox& sink);
    void publish(const ImageHandle& frame);
    void pause() noexcept {
        paused_.store(true, std::memory_order_release);
    }
    void resume() noexcept {
        paused_.store(false, std::memory_order_release);
    }
    [[nodiscard]] bool paused() const noexcept {
        return paused_.load(std::memory_order_acquire);
    }
    // Frames published while paused.
    [[nodiscard]] std::uint64_t discarded() const noexcept {
        return discarded_.load(std::memory_order_relaxed);
    }

private:
    std::mutex mutex_;
    std::array<FrameMailbox*, kMaxSinks> sinks_{};
    std::atomic<bool> paused_{false};
    std::atomic<std::uint64_t> discarded_{0};
};

} // namespace tessera::frames
