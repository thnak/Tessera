// SPDX-License-Identifier: MIT
//
// The worker half of a `<Lottie>` (ADR-154): decoding and rasterizing one document off the UI
// thread. A job holds one document. It has at most one task in flight: from the post until
// `finished` reads true the worker owns its data, otherwise the UI thread does. Every task owns the
// job, so nothing refers to a binding that is gone: the binding cancels the job and clears `owner`.
//
// ThorVG draws with a raster pool of the thread that made the canvas, so the executor's interactive
// lane must be one thread.

#pragma once

#include "tessera/rendering/path/lottie_animation.hpp"
#include "tessera/runtime/async.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace tessera::runtime {
class IoTaskExecutor;
} // namespace tessera::runtime

namespace tessera::ui::lottie {

// What makes one raster different from another.
struct LottieRasterKey {
    double frame = -1.0;
    rendering::path::LottieFit fit = rendering::path::LottieFit::contain;
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    [[nodiscard]] bool operator==(const LottieRasterKey&) const = default;
};

// Told on the UI thread that the task in flight is done.
class LottieJobOwner {
public:
    virtual void job_finished() = 0;

protected:
    ~LottieJobOwner() = default;
};

struct LottieJob {
    enum class Task : std::uint8_t { None, Load, Raster };

    // UI thread only.
    Task pending = Task::None;
    LottieJobOwner* owner = nullptr;
    // Cancelled when the binding drops the document: a queued task then does nothing.
    runtime::CancellationSource cancel;
    // Set by the worker, last.
    std::atomic<bool> finished{false};

    // The task's data.
    std::vector<std::byte> document; // freed once decoded
    std::unique_ptr<rendering::path::LottieAnimation> animation;
    std::vector<rendering::path::LottieMarker> markers;
    float frame_count = 0.0F;
    float frame_rate = 0.0F;
    LottieRasterKey request;
    std::vector<std::uint8_t> pixels; // `request`, as straight-alpha RGBA8
    std::optional<rendering::path::LottieError> error;
};

// Queues `task` of `job`. False when the executor refuses it; the job is then as it was.
[[nodiscard]] bool post_lottie_task(runtime::IoTaskExecutor& executor,
                                    const std::shared_ptr<LottieJob>& job, LottieJob::Task task);

} // namespace tessera::ui::lottie
