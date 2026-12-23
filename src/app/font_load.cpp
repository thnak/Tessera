// SPDX-License-Identifier: MIT

#include "font_faces.hpp"
#include "font_load.hpp"
#include "tessera/runtime/worker_io_executor.hpp"

#include <atomic>
#include <exception>
#include <stdexcept>

namespace tessera::app::detail {

// Shared with the worker: an abandoned read may return after the group is gone.
struct GroupFonts::Job {
    std::string path;
    std::vector<std::string> extra_paths;
    std::atomic<bool> cancelled{false};
    // Written by the body, read by the UI thread after the completion (the queue orders them).
    std::vector<ui::text::FontFace> faces;
    std::string error;
    bool done = false; // UI thread only
};

GroupFonts::GroupFonts(runtime::CompletionQueue::WakeFn wake, void* wake_context) {
    completions_.set_wake(wake, wake_context);
}

GroupFonts::~GroupFonts() {
    if (job_ != nullptr) {
        job_->cancelled.store(true, std::memory_order_relaxed);
    }
    own_.reset(); // bounded by the executor's shutdown deadline
}

void GroupFonts::start(const FontRequest& request) {
    if (failed()) {
        throw std::runtime_error(error_);
    }
    if (ready() || loading_) {
        return;
    }
    if (!request.data.empty() || request.blocking || request.path.empty()) {
        faces_ = load_font_faces(request.path, request.extra_paths, request.data);
        return;
    }
    job_ = std::make_shared<Job>();
    job_->path = request.path;
    job_->extra_paths = request.extra_paths;
    runtime::IoTaskExecutor* executor = request.executor;
    if (executor == nullptr) {
        runtime::WorkerIoExecutor::Config config{1, 1, 2};
        own_ = std::make_unique<runtime::WorkerIoExecutor>(completions_, config);
        executor = own_.get();
    }
    runtime::IoTask task;
    task.work = [job = job_] {
        if (job->cancelled.load(std::memory_order_relaxed)) {
            return;
        }
        try {
            job->faces = load_font_faces(job->path, job->extra_paths, {});
        } catch (const std::exception& error) {
            job->error = error.what();
        }
    };
    task.completion = [weak = std::weak_ptr<Job>(job_)] {
        if (const std::shared_ptr<Job> job = weak.lock()) {
            job->done = true;
        }
    };
    loading_ = true;
    if (!executor->post(std::move(task))) {
        job_->error = "tessera app window: the font load was refused by the I/O executor";
        job_->done = true;
    }
}

bool GroupFonts::poll() {
    if (!loading_) {
        return false;
    }
    (void)completions_.run(1);
    if (!job_->done) {
        return false;
    }
    loading_ = false;
    faces_ = std::move(job_->faces);
    error_ = std::move(job_->error);
    if (faces_.empty() && error_.empty()) {
        error_ = "tessera app window: the font load produced no face";
    }
    job_.reset();
    own_.reset(); // the body has returned, so the join is immediate
    return true;
}

std::optional<std::string> GroupFonts::take_error() {
    if (error_.empty() || error_taken_) {
        return std::nullopt;
    }
    error_taken_ = true;
    return error_;
}

} // namespace tessera::app::detail
