// SPDX-License-Identifier: MIT
//
// `ObservablePublisher<T>`: the legal cross-thread route to `Observable<T>::set()` (which is
// UI-thread only), per compute-dataflow section 6.2 and ADR-102 decision 2; slice S1.
//
//   producer thread (any)              UI thread
//   ---------------------              ---------
//   publish(v): mailbox.publish(v)     completion handler -> drain():
//   if (!pending.exchange(true)):        if (interval elapsed): observable.set(mailbox.take())
//     queue.post(one-shot drain)         pending.store(false)
//
// Shape and rules:
//   * at most one completion is ever pending: `publish` posts only when it wins the flag
//     exchange, and `drain` clears the flag only after it has looked at the mailbox, so a
//     publish racing a drain either lands before the take (and is set in this drain) or after
//     it (and posts its own completion). No wake is lost and none is duplicated.
//   * `publish` is wait-free and allocation-free (one mailbox publish, one atomic exchange,
//     one bounded queue post). `drain` is likewise allocation-free.
//   * `drain` respects `min_interval` on the injected `Clock`: while the interval has not
//     elapsed since the last *accepted* set, it leaves the value in the mailbox and reports
//     false, so the newest value is still there when the interval expires and the owner calls
//     `drain` again (the owner's timer tick at the min-interval cadence is what calls it;
//     this class does not own a timer). The first drain after construction always passes.
//   * the observable is set only from `drain`, which the contract requires to run on the UI
//     thread (the completion handler). `Observable::set` itself returns whether the value
//     changed; `drain` propagates that as "published", so re-publishing an equal value costs
//     one mailbox take and no notification.
//
// Lifetime: the publisher borrows the observable, the queue and the clock. The owner must
// stop publishing (no producer may call `publish` after this point) and let any queued drain
// completion run or discard it before destroying the publisher, and the observable must
// outlive the publisher for the same reason. `stop_publishing()` is the explicit form of the
// first half: after it, `publish` drops values (counted) and never posts.

#pragma once

#include "tessera/appfw/latest_mailbox.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace tessera::appfw {

struct PublishConfig {
    // Minimum seconds between accepted sets, on the injected clock. 0 (the default) means
    // every drain publishes; 0.25 is the metrics cadence of section 6.2.
    double min_interval_seconds = 0.0;
};

template<typename T> class ObservablePublisher {
    static_assert(std::is_trivially_copyable_v<T>,
                  "ObservablePublisher<T> stages values through a LatestMailbox; T must be "
                  "trivially copyable");

public:
    // `target`, `ui_queue` and `clock` are borrowed and must outlive this publisher (see the
    // header). `priority` is where the drain completion is posted; Visible, matching the
    // service-stop cadence the publisher is usually part of.
    ObservablePublisher(Observable<T>& target, runtime::CompletionQueue& ui_queue,
                        runtime::Clock& clock, PublishConfig cfg = {},
                        runtime::CompletionPriority priority = runtime::CompletionPriority::Visible)
        : target_(&target),
          queue_(&ui_queue),
          clock_(&clock),
          priority_(priority),
          min_interval_(cfg.min_interval_seconds > 0.0 && std::isfinite(cfg.min_interval_seconds)
                            ? cfg.min_interval_seconds
                            : 0.0) {}

    ObservablePublisher(const ObservablePublisher&) = delete;
    ObservablePublisher& operator=(const ObservablePublisher&) = delete;
    ObservablePublisher(ObservablePublisher&&) = delete;
    ObservablePublisher& operator=(ObservablePublisher&&) = delete;

    // Producer thread: stages the value and posts the one pending completion. After
    // `stop_publishing()` the value is dropped (counted in `after_stop_drops()`) and nothing
    // posts. Wait-free and allocation-free.
    void publish(const T& value) noexcept {
        publish_impl(value);
    }
    void publish(T&& value) noexcept {
        publish_impl(std::move(value));
    }

    // UI thread, from the completion handler (or the owner's timer tick at the min-interval
    // cadence): sets the observable once if a new value is waiting and the interval has
    // elapsed. Returns true exactly when the observable's value changed.
    [[nodiscard]] bool drain() noexcept {
        typename LatestMailbox<T>::Snapshot snapshot{};
        if (!mailbox_.peek(snapshot)) {
            pending_.store(false, std::memory_order_seq_cst);
            return false;
        }
        const double now = clock_->now_seconds();
        if (has_published_ && (now - last_published_seconds_) < min_interval_) {
            // Too soon: leave the value staged and the flag set, so the owner's next tick
            // (or the next completion) drains it once the interval has passed.
            return false;
        }
        if (!mailbox_.take(snapshot)) {
            // A peek said there was a value and the take found none only if a second drainer
            // ran concurrently, which the UI-thread contract forbids; stay total regardless.
            pending_.store(false, std::memory_order_seq_cst);
            return false;
        }
        const bool changed = target_->set(snapshot.value);
        if (changed) {
            has_published_ = true;
            last_published_seconds_ = now;
        }
        // Clear the pending flag only now: a publish that landed during the take above is
        // either this snapshot (already consumed) or a newer generation still in the mailbox,
        // whose publish observed the flag set and therefore posted nothing. Re-arming here
        // must therefore be followed by a re-check - if a newer generation is waiting, post
        // its completion from this same drain instead of trusting that publish to have done
        // so. The mailbox is the source of truth, the flag only the wake hint.
        pending_.store(false, std::memory_order_seq_cst);
        if (mailbox_.has_unconsumed() && !pending_.exchange(true, std::memory_order_seq_cst)) {
            post_drain_completion();
        }
        return changed;
    }

    // UI thread: after this call no producer may publish (the contract above); later calls
    // drop. Idempotent race-free against concurrent `publish` by the atomic flag.
    void stop_publishing() noexcept {
        stopped_.store(true, std::memory_order_seq_cst);
    }
    [[nodiscard]] bool stopped() const noexcept {
        return stopped_.load(std::memory_order_seq_cst);
    }

    // Diagnostics: publishes that dropped because the publisher was stopped, and completions
    // actually posted. Both relaxed atomics, readable anywhere.
    [[nodiscard]] std::uint64_t after_stop_drops() const noexcept {
        return after_stop_drops_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t completions_posted() const noexcept {
        return completions_posted_.load(std::memory_order_relaxed);
    }

private:
    template<typename U> void publish_impl(U&& value) noexcept {
        if (stopped_.load(std::memory_order_seq_cst)) {
            after_stop_drops_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        mailbox_.publish(std::forward<U>(value));
        // Re-check stopped after staging: a stop racing this publish may have landed between
        // the flag load and the mailbox write. The staged value is harmless (drain after stop
        // still respects the interval and take semantics), but posting after stop would wake
        // a draining owner pointlessly, so the exchange is skipped only when stop is visible;
        // the race window where stop lands after the exchange simply posts one last drain,
        // which the owner discards by the same contract.
        if (stopped_.load(std::memory_order_seq_cst)) {
            after_stop_drops_.fetch_add(1, std::memory_order_relaxed);
            return; // the staged value is never drained: the publisher is stopped
        }
        if (!pending_.exchange(true, std::memory_order_seq_cst)) {
            post_drain_completion();
        }
    }

    void post_drain_completion() noexcept {
        // The completion only wakes the owner; it captures `this` raw, which is safe under
        // the header's lifetime rule (the owner discards queued completions before the
        // publisher dies).
        const bool posted = queue_->post(priority_, [this] { (void)this->drain(); });
        if (posted) {
            completions_posted_.fetch_add(1, std::memory_order_relaxed);
        } else {
            // The bounded queue refused: clear the flag so the next publish retries the post
            // instead of believing a wake is queued. The staged value is not lost - the
            // mailbox still holds it for the next drain the owner performs.
            pending_.store(false, std::memory_order_seq_cst);
        }
    }

    Observable<T>* target_ = nullptr;
    runtime::CompletionQueue* queue_ = nullptr;
    runtime::Clock* clock_ = nullptr;
    runtime::CompletionPriority priority_;
    double min_interval_ = 0.0;

    LatestMailbox<T> mailbox_{};
    std::atomic<bool> pending_{false};
    std::atomic<bool> stopped_{false};
    std::atomic<std::uint64_t> after_stop_drops_{0};
    std::atomic<std::uint64_t> completions_posted_{0};

    // UI-thread only bookkeeping (written by `drain`, read by `drain`).
    bool has_published_ = false;
    double last_published_seconds_ = 0.0;
};

} // namespace tessera::appfw
