// SPDX-License-Identifier: MIT

#pragma once

#include "dev_commands.hpp"
#include "dev_session.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_executor.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

// Reloads for a session something is watching: the build runs on a worker while the old tree stays
// live, and the swap happens in `poll()` or `finish()` on the session's thread. One build is out at
// a time. Every method belongs to the session's thread and none of them waits.
namespace tessera::dev {

class DevReloader {
public:
    // Runs a task off the session's thread; false when it cannot. A test passes a manual executor.
    using Post = std::function<bool(std::function<void()>)>;

    // Without `post` the reloader owns one worker thread.
    explicit DevReloader(DevSession& session, Post post = {});
    // Cancels the build that is out and joins the owned worker.
    ~DevReloader();
    DevReloader(const DevReloader&) = delete;
    DevReloader& operator=(const DevReloader&) = delete;

    // Looks for edited files, off thread too. Nothing while a build is out.
    void check_files();
    // Applies a finished file change: whether it applied, or nullopt when there was none.
    [[nodiscard]] std::optional<bool> poll();

    // A request line. One that reloads is held until its build is ready (nullopt, then
    // `finish()`); any other is answered at once. No further line is taken while one is held.
    [[nodiscard]] std::optional<DevReply> submit(std::string_view line);
    [[nodiscard]] std::optional<DevReply> finish();

    [[nodiscard]] bool holding() const noexcept {
        return !held_.empty();
    }
    [[nodiscard]] bool building() const noexcept {
        return job_ != nullptr;
    }

private:
    struct Job {
        tessera::runtime::CancellationSource cancel;
        ReloadBuild build;
        std::atomic<bool> done{false};
    };
    // Supersedes the build that is out.
    void start(ReloadRequest request);
    [[nodiscard]] bool ready() const noexcept {
        return job_ != nullptr && job_->done.load(std::memory_order_acquire);
    }

    DevSession& session_;
    std::shared_ptr<Job> job_;
    std::string held_;
    tessera::runtime::CompletionQueue completions_; // the worker's constructor needs one
    std::unique_ptr<tessera::runtime::WorkerExecutor> worker_;
    Post post_;
};

} // namespace tessera::dev
