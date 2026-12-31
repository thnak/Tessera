// SPDX-License-Identifier: MIT
//
// The document and its frames: posting to the worker and taking over what it made.

#include "lottie_binding_impl.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace tessera::ui::lottie {
namespace {

namespace path = rendering::path;

} // namespace

// A task still queued does nothing; one running finishes into a job nobody reads.
void LottieBinding::Impl::drop_job() noexcept {
    if (job != nullptr) {
        job->owner = nullptr;
        job->cancel.cancel();
        job.reset();
    }
    loaded = false;
    retry = false;
    raster.reset();
}

void LottieBinding::Impl::fail(path::LottieError error) {
    failure = error;
    report_error = true;
    drop_job();
    mark_dirty();
}

void LottieBinding::Impl::apply_range() {
    if (!loaded) {
        return;
    }
    const double total = job->frame_count;
    double begin = 0.0;
    double end = total;
    const auto named = marker.empty()
                           ? job->markers.end()
                           : std::ranges::find(job->markers, marker, &path::LottieMarker::name);
    if (named != job->markers.end()) {
        begin = named->segment.begin;
        end = named->segment.end;
    } else {
        begin = std::clamp(segment_start.value_or(0.0), 0.0, total);
        end = std::clamp(segment_end.value_or(total), 0.0, total);
    }
    if (!(end > begin)) {
        begin = 0.0;
        end = total;
    }
    playback.set_range(begin, end, job->frame_rate);
}

runtime::IoTaskExecutor* LottieBinding::Impl::executor() const {
    return content.executor != nullptr ? content.executor(content.context) : nullptr;
}

void LottieBinding::Impl::load() {
    load_due = false;
    drop_job();
    failure.reset();
    playback = LottiePlayback{};
    mark_dirty();
    if (content.asset == nullptr || content.device == nullptr || executor() == nullptr) {
        fail(path::LottieError::unsupported);
        return;
    }
    const std::span<const std::byte> bytes = content.asset(content.context, src);
    if (bytes.empty()) {
        fail(path::LottieError::invalid_argument);
        return;
    }
    if (bytes.size() > path::LottieLimits{}.max_input_bytes) {
        fail(path::LottieError::input_too_large); // refused before the copy
        return;
    }
    job = std::make_shared<LottieJob>();
    job->owner = this;
    job->document.assign(bytes.begin(), bytes.end());
    post(LottieJob::Task::Load);
}

void LottieBinding::Impl::post(LottieJob::Task task) {
    runtime::IoTaskExecutor* const worker = executor();
    retry = worker == nullptr || !post_lottie_task(*worker, job, task);
}

// Takes over what the task in flight produced, if it is done.
void LottieBinding::Impl::harvest() {
    if (job == nullptr || job->pending == LottieJob::Task::None ||
        !job->finished.load(std::memory_order_acquire)) {
        return;
    }
    const LottieJob::Task task = std::exchange(job->pending, LottieJob::Task::None);
    if (task == LottieJob::Task::Raster) {
        if (job->error) {
            raster.skip(job->request);
        } else {
            raster.accept(job->pixels, job->request);
            mark_dirty();
        }
        return;
    }
    if (job->error) {
        fail(*job->error);
        return;
    }
    loaded = true;
    apply_range();
    playback.set_loop(loop);
    playback.set_speed(speed);
    playback.set_playing(playing.value_or(default_playing));
    counting = false;
    mark_dirty(); // paint says how large the raster is
}

// Loads a refused document again, or asks for the frame playback is on if it is not drawn.
void LottieBinding::Impl::request() {
    if (job == nullptr || job->pending != LottieJob::Task::None) {
        return;
    }
    if (!loaded) {
        post(LottieJob::Task::Load);
        return;
    }
    retry = false;
    const LottieRasterKey key{playback.frame(), fit, want_width, want_height};
    if (key.width == 0 || key == raster.key() || !on_screen()) {
        return;
    }
    job->request = key;
    post(LottieJob::Task::Raster);
}

void LottieBinding::Impl::job_finished() {
    harvest();
    wake(last_now_s); // the tick asks for the next frame and runs the handlers
    if (content.content_ready != nullptr) {
        content.content_ready(content.context);
    }
}

} // namespace tessera::ui::lottie
