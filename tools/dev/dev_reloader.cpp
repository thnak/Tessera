// SPDX-License-Identifier: MIT

#include "dev_reloader.hpp"

#include <utility>

namespace tessera::dev {
namespace {

// A build is finite, so shutting down waits for it rather than leaving its thread behind.
constexpr double kJoinSeconds = 600.0;

} // namespace

DevReloader::DevReloader(DevSession& session, Post post)
    : session_(session),
      post_(std::move(post)) {
    if (!post_) {
        tessera::runtime::WorkerExecutor::Config config;
        config.shutdown_deadline_seconds = kJoinSeconds;
        worker_ = std::make_unique<tessera::runtime::WorkerExecutor>(completions_, config);
        post_ = [this](std::function<void()> task) { return worker_->post(std::move(task)); };
    }
}

DevReloader::~DevReloader() {
    if (job_ != nullptr) {
        job_->cancel.cancel(tessera::runtime::CancelReason::Shutdown);
    }
    if (worker_ != nullptr) {
        (void)worker_->shutdown();
    }
}

void DevReloader::start(ReloadRequest request) {
    if (job_ != nullptr) {
        job_->cancel.cancel();
    }
    job_ = std::make_shared<Job>();
    const auto run = [job = job_, request = std::move(request)] {
        job->build = build_reload(request, job->cancel.token());
        job->done.store(true, std::memory_order_release);
    };
    if (!post_(run)) {
        run(); // nothing else is queued, so a refusal means the worker is gone
    }
}

void DevReloader::check_files() {
    if (job_ == nullptr) {
        ReloadRequest request = session_.reload_request();
        request.unless_signature = session_.signature();
        start(std::move(request));
    }
}

std::optional<bool> DevReloader::poll() {
    if (holding() || !ready()) {
        return std::nullopt;
    }
    const std::shared_ptr<Job> job = std::move(job_);
    if (job->build.skipped) {
        return std::nullopt;
    }
    return session_.apply_reload(std::move(job->build));
}

std::optional<DevReply> DevReloader::submit(std::string_view line) {
    if (!reloads(line)) {
        return handle_request(session_, line);
    }
    held_ = line;
    start(session_.reload_request());
    return std::nullopt;
}

std::optional<DevReply> DevReloader::finish() {
    if (!holding() || !ready()) {
        return std::nullopt;
    }
    const std::shared_ptr<Job> job = std::move(job_);
    session_.offer_build(std::move(job->build));
    DevReply reply = handle_request(session_, held_);
    session_.offer_build(std::nullopt); // a refused command leaves it unused
    held_.clear();
    return reply;
}

} // namespace tessera::dev
