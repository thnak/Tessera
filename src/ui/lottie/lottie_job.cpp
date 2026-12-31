// SPDX-License-Identifier: MIT

#include "lottie_job.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <exception>
#include <utility>

namespace tessera::ui::lottie {
namespace {

namespace path = rendering::path;

void load(LottieJob& job) {
    auto loaded = path::LottieAnimation::load(job.document);
    job.document = {};
    if (!loaded) {
        job.error = loaded.error();
        return;
    }
    job.animation = std::move(*loaded);
    job.markers = job.animation->markers();
    job.frame_count = job.animation->frame_count();
    job.frame_rate = job.animation->frame_rate();
}

void raster(LottieJob& job) {
    const LottieRasterKey& key = job.request;
    job.pixels.resize(std::size_t{key.width} * key.height * 4U);
    if (const auto drawn = job.animation->render(static_cast<float>(key.frame), key.width,
                                                 key.height, key.fit, job.pixels);
        !drawn) {
        job.error = drawn.error();
    }
}

void run(LottieJob& job, LottieJob::Task task) noexcept {
    job.error.reset();
    if (job.cancel.cancelled()) {
        return;
    }
    try {
        if (task == LottieJob::Task::Load) {
            load(job);
        } else {
            raster(job);
        }
    } catch (const std::exception&) {
        job.error = path::LottieError::backend_failure; // out of memory
    }
}

} // namespace

bool post_lottie_task(runtime::IoTaskExecutor& executor, const std::shared_ptr<LottieJob>& job,
                      LottieJob::Task task) {
    job->pending = task;
    job->finished.store(false, std::memory_order_relaxed);
    runtime::IoTask work;
    work.work = [job, task] {
        run(*job, task);
        job->finished.store(true, std::memory_order_release);
    };
    work.completion = [job] {
        if (job->owner != nullptr) {
            job->owner->job_finished();
        }
    };
    if (!executor.post(std::move(work))) {
        job->pending = LottieJob::Task::None;
        return false;
    }
    return true;
}

} // namespace tessera::ui::lottie
