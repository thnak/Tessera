// SPDX-License-Identifier: MIT
//
// Where the continuations of async handlers and effects wait while the app is suspended (ADR-124
// decision 4). A generated run `co_await`s the gate after each step: an open gate costs one branch,
// a shut one holds the run until the app is back. The request itself keeps going and completes;
// only what would run next waits, so no setter runs in a suspended app.
//
// The wait list is bounded by `kParkedCompletions`. One more drops the oldest run, counted: it
// resumes with `false` and ends without running anything else. Waiting runs resume in the order
// their steps completed, under the completion queue's per-tick budget. All on the drain thread.

#pragma once

#include "tessera/runtime/task.hpp"

#include <coroutine>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>

namespace tessera::appfw {

// Completions held for a suspended app (ADR-124 decision 6).
inline constexpr std::size_t kParkedCompletions = 32;

class DeliveryGate {
    struct Parked {
        runtime::detail::TaskStateBase* waiter = nullptr; // null once the run is past the wait
        bool dropped = false;
    };

public:
    // `co_await`ed by a run: true when it may go on, false when its place was given up.
    class Delivery {
    public:
        explicit Delivery(DeliveryGate& gate) noexcept
            : gate_(&gate) {}
        Delivery(const Delivery&) = delete;
        Delivery& operator=(const Delivery&) = delete;
        // A cancelled run's frame goes away while it waits.
        ~Delivery() {
            if (parked_ != nullptr) {
                parked_->waiter = nullptr;
            }
        }

        [[nodiscard]] bool await_ready() const noexcept {
            return !gate_->shut_;
        }

        template<typename ParentPromise>
        void await_suspend(std::coroutine_handle<ParentPromise> parent) {
            const std::shared_ptr<runtime::detail::TaskStateBase> state =
                parent.promise().self_.lock();
            if (state == nullptr) {
                throw std::logic_error("task awaited outside a Tessera task coroutine");
            }
            state->arm_cancel_wakeup();
            parked_ = std::make_shared<Parked>(Parked{state.get(), false});
            gate_->park(parked_);
        }

        [[nodiscard]] bool await_resume() noexcept {
            if (parked_ == nullptr) {
                return true;
            }
            parked_->waiter = nullptr;
            return !parked_->dropped;
        }

    private:
        DeliveryGate* gate_;
        std::shared_ptr<Parked> parked_;
    };

    [[nodiscard]] Delivery wait() noexcept {
        return Delivery(*this);
    }

    void shut() noexcept {
        shut_ = true;
    }
    // Lets every waiting run go on, oldest first.
    void open() {
        shut_ = false;
        for (const std::shared_ptr<Parked>& entry : parked_) {
            if (entry->waiter != nullptr) {
                entry->waiter->post_resume();
            }
        }
        parked_.clear();
    }
    [[nodiscard]] bool is_shut() const noexcept {
        return shut_;
    }
    [[nodiscard]] std::size_t parked() const noexcept {
        std::size_t count = 0;
        for (const std::shared_ptr<Parked>& entry : parked_) {
            count += entry->waiter != nullptr ? 1U : 0U;
        }
        return count;
    }
    [[nodiscard]] std::size_t dropped() const noexcept {
        return dropped_;
    }

private:
    void park(const std::shared_ptr<Parked>& entry) {
        std::erase_if(parked_,
                      [](const std::shared_ptr<Parked>& held) { return held->waiter == nullptr; });
        if (parked_.size() >= kParkedCompletions) {
            const std::shared_ptr<Parked> oldest = parked_.front();
            parked_.erase(parked_.begin());
            oldest->dropped = true;
            ++dropped_;
            oldest->waiter->post_resume();
        }
        parked_.push_back(entry);
    }

    std::vector<std::shared_ptr<Parked>> parked_;
    std::size_t dropped_ = 0;
    bool shut_ = false;
};

} // namespace tessera::appfw
