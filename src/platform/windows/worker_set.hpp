// SPDX-License-Identifier: MIT
//
// Threads whose owner went away before they did (issue #1303). Closing an audio stream or a media
// session happens on the UI thread, which must not wait for a device or a decoder; the thread moves
// here instead. Whoever outlives every stream (the audio output, the media provider) owns the set
// and joins in its destructor, so no thread is ever detached.

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace tessera::platform::windows {

class WorkerSet {
public:
    WorkerSet() = default;
    ~WorkerSet() {
        join_all();
    }
    WorkerSet(const WorkerSet&) = delete;
    WorkerSet& operator=(const WorkerSet&) = delete;

    // Runs `work` on a new thread and frees the threads that have ended. `work` must not throw.
    void run(std::function<void()> work) {
        const std::lock_guard lock(mutex_);
        std::erase_if(workers_, [](Worker& worker) {
            if (!worker.done->load(std::memory_order_acquire)) {
                return false;
            }
            worker.thread.join(); // it is past its last statement
            return true;
        });
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::thread thread([work = std::move(work), done]() mutable {
            work();
            work = nullptr; // the captures die on this thread, before it counts as done
            done->store(true, std::memory_order_release);
        });
        workers_.push_back(Worker{std::move(thread), std::move(done)});
    }

    void join_all() {
        const std::lock_guard lock(mutex_);
        for (Worker& worker : workers_) {
            worker.thread.join();
        }
        workers_.clear();
    }

private:
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex mutex_;
    std::vector<Worker> workers_;
};

} // namespace tessera::platform::windows
