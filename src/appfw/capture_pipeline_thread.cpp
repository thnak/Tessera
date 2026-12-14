// SPDX-License-Identifier: MIT
//
// The compute-thread half of CapturePipelineService: the interim member-thread loop and the
// Service coroutines (design 4.2). Split from capture_pipeline.cpp by responsibility - this TU
// owns *when* steps happen, the other owns *what* a step does.
//
// **Interim primitive (S1 migration point).** The loop runs on a member `std::thread` joined
// cooperatively in `stop()`. S1's `ServiceThread` is not in the tree yet (parallel lane) and
// `WorkerExecutor` is a job pool, not a life-of-device loop blocked on a ring, so the member
// thread is the safer existing primitive. When S1 lands, `start_thread`/`request_thread_stop`
// become a `ServiceThread::start` in the service's TaskScope and `stop()` awaits its `join()`
// on the completion queue bounded by the deadline; the seam (`step_once`) does not change.

#include "capture_pipeline_impl.hpp"
#include "tessera/appfw/capture_pipeline.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace tessera::appfw {

void CapturePipelineService::Impl::thread_loop() {
    thread_running_flag.store(true, std::memory_order_release);
    while (!thread_stop_requested.load(std::memory_order_acquire)) {
        {
            std::unique_lock lock(work_mutex);
            // Park until work arrives or stop is requested. The timeout is a hang guard only.
            // While parked the loop is legitimately idle (waiting for the next frame), so the
            // progress registration (heavy-memory-v1 section 7's tail) is paused: a blocked
            // capture thread must never read as a stalled one. Resumption re-bases its clock.
            if (progress_registration != nullptr) {
                progress_registration->set_expecting_progress(false);
            }
            work_cv.wait_for(lock, std::chrono::milliseconds(2), [this] {
                return thread_stop_requested.load(std::memory_order_acquire) || !commands.empty() ||
                       ring_count > 0;
            });
            if (progress_registration != nullptr) {
                progress_registration->set_expecting_progress(true);
            }
        }
        if (thread_stop_requested.load(std::memory_order_acquire)) {
            break;
        }
        // One deterministic step: commands, one poll, the stage, metrics. The thread calls
        // the same code a test calls by hand, so both paths are one implementation.
        if (owner_service != nullptr) {
            (void)owner_service->step_once();
        }
    }
    thread_running_flag.store(false, std::memory_order_release);
}

bool CapturePipelineService::start_thread() {
    if (impl_->thread_started) {
        return true;
    }
    impl_->thread_stop_requested.store(false, std::memory_order_release);
    impl_->owner_service = this;
    impl_->worker = std::thread([this] { impl_->thread_loop(); });
    impl_->thread_started = true;
    return true;
}

void CapturePipelineService::request_thread_stop() {
    impl_->thread_stop_requested.store(true, std::memory_order_release);
    impl_->notify_work();
}

runtime::Task<ServiceStatus> CapturePipelineService::start(StartContext& ctx) {
    return run_start(ctx, *this);
}

runtime::Task<void> CapturePipelineService::stop(StopContext& ctx) {
    return run_stop(ctx, *this);
}

runtime::Task<ServiceStatus> CapturePipelineService::run_start(StartContext,
                                                               CapturePipelineService& self) {
    self.start_thread();
    self.refresh_devices();
    co_return ServiceStatus::Ok;
}

runtime::Task<void> CapturePipelineService::run_stop(StopContext, CapturePipelineService& self) {
    self.request_thread_stop();
    // Cooperative join on the stop sequence's queue drain (never in a tick): the loop checks
    // the stop flag every iteration (2 ms hang guard), so this returns promptly, and the
    // runner's deadline bounds it - a thread that misses it is Abandoned and its impl core
    // stays alive, so a late exit cannot dangle (design 4.2 rule 2). S1's ServiceThread::join
    // replaces this join when that primitive lands.
    if (self.impl_->worker.joinable()) {
        self.impl_->worker.join();
        self.impl_->thread_started = false;
    }
    self.impl_->apply_close();
    co_return;
}

} // namespace tessera::appfw
