// SPDX-License-Identifier: MIT
//
// `ActivityRegistry` / `ActivityGuard` (docs/design/appfw-vs-gpui.md section 9 item 4). See the
// header for the layering decision and the park semantics. The three shapes that matter:
//
//   * the stamps live in a shared core (`ProgressRegistration`): the running total and per-slot
//     holder counts are atomics there, so `has_active()` is one relaxed load and a release after
//     the registry died settles kept-alive memory instead of dangling;
//   * the table is bounded and refuses instead of growing (`PressureRegistry`): capacity is
//     fixed at construction, a full table or an empty reason returns an inactive guard and
//     bumps the refusal counter;
//   * the slot stamp/free are the only mutex-held moments (the `Observable` remove shape): a
//     bounded scan under the table lock, no callbacks, no allocation, no formatting. The
//     holder bump rides inside that same locked scan (see `acquire`), which is what makes
//     sharing a slot race-free; the lock-free half is `release`'s decrement and every read.
//
// Slot lifecycle and the ordering that keeps the total honest:
//
//   * stamp (acquire, under mutex): the first slot with id == 0 gets a fresh monotonic id, the
//     reason, and holders = 1, all under the lock before the id is published (release store).
//   * held: id != 0. Another acquire of the same reason finds this slot under the lock, bumps
//     `holders`, and takes the returned id. A release decrements lock-free; only its 1 -> 0
//     transition re-takes the mutex to free the slot.
//   * free (last release, under mutex): id is zeroed and the reason cleared, so a later acquire
//     reuses the slot. A concurrent acquire of the same reason either bumped before the
//     decrement (holders never reached 0, no free) or scans after the free (fresh stamp).
//   * The total is incremented after the holder bump and decremented after the holder drop,
//     so `has_active()` never reads non-zero for a hold that never took a slot; the only
//     stale window is one instruction inside `acquire`, and only ever costs one extra clamp.
//   * Destruction detaches: every live slot's id is zeroed under the mutex. A guard released
//     afterwards searches by its (now unknown) id, finds nothing, and settles only the total -
//     exactly the `PressureRegistration` unregister-after-registry-death shape.

#include "tessera/app/activity_guard.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::app {

namespace {

// The slot index holding `id` in `core`, or `capacity` when detached/unknown. Lock-free: the
// id is atomic and monotonic, so a stale read merely misses (the detach case) and retries
// never loop - ids are never reused, so a miss is final.
[[nodiscard]] std::size_t slot_for_id(const detail::ActivityCore& core, std::uint64_t id) noexcept {
    for (std::size_t index = 0; index < core.capacity; ++index) {
        if (core.slots[index].id.load(std::memory_order_acquire) == id) {
            return index;
        }
    }
    return core.capacity;
}

void publish_refused(diagnostics::MetricsRegistry* metrics, std::size_t metric_id,
                     std::uint64_t refused_total) noexcept {
    if (metrics != nullptr) {
        metrics->set(metric_id, refused_total);
    }
}

} // namespace

ActivityRegistry::ActivityRegistry(std::size_t capacity, diagnostics::Logger* logger,
                                   diagnostics::MetricsRegistry* metrics)
    : core_(std::make_shared<detail::ActivityCore>()),
      logger_(logger),
      metrics_(metrics) {
    core_->capacity = std::max<std::size_t>(capacity, 1);
    core_->slots = std::make_unique<detail::ActivityCore::Slot[]>(core_->capacity);
    if (metrics_ != nullptr) {
        active_gauge_metric_ = metrics_->add_gauge("app.activity.active");
        refused_metric_ = metrics_->add_counter("app.activity.refused");
        core_->metrics = metrics_;
        core_->active_metric = active_gauge_metric_;
        core_->metered.store(true, std::memory_order_release);
        publish_gauges();
    }
}

ActivityRegistry::~ActivityRegistry() {
    // Detach every live slot so a guard released afterwards finds no id to free (the
    // `PressureRegistration`/`ProgressWatchdog` destructor shape). The core itself stays alive
    // through the guards' shared_ptrs; only the stamps are cleared here.
    const std::lock_guard<std::mutex> lock(core_->mutex);
    core_->metrics = nullptr;
    for (std::size_t index = 0; index < core_->capacity; ++index) {
        core_->slots[index].id.store(0, std::memory_order_release);
        core_->slots[index].reason = {};
    }
}

void ActivityRegistry::publish_gauges() noexcept {
    if (metrics_ == nullptr) {
        return;
    }
    {
        const std::lock_guard<std::mutex> lock(core_->mutex);
        metrics_->set(active_gauge_metric_, core_->total.load(std::memory_order_relaxed));
    }
    publish_refused(metrics_, refused_metric_, core_->refused.load(std::memory_order_relaxed));
}

ActivityGuard ActivityRegistry::acquire(std::string_view reason) noexcept {
    if (reason.empty()) {
        publish_refused(metrics_, refused_metric_,
                        core_->refused.fetch_add(1, std::memory_order_relaxed) + 1);
        return {};
    }
    // The search, the stamp and the holder bump all happen under `mutex_`. That is what makes
    // "share the slot of an already-held reason" race-free: a concurrent last release of that
    // reason frees its slot under the same mutex, so this thread either bumps a live slot or
    // stamps a fresh one - never a slot freed and re-stamped in between. The bump is an atomic
    // add *inside* the lock, while the lock-free path is `release`'s decrement (and every read):
    // contention is one bounded scan with no callbacks, and two threads acquiring different
    // reasons serialise on the scan, not on the count. (The stamps live in the shared core for
    // the post-mortem release, not to make acquire lock-free.)
    std::uint64_t slot_id = 0;
    {
        const std::lock_guard<std::mutex> lock(core_->mutex);
        // Prefer the slot already holding this reason: one slot per reason keeps the
        // snapshot's aggregation free (equal names already share holders). The reason read is
        // under the mutex, where stamps are written; `holders != 0` excludes a slot whose
        // last release is between its decrement and its free below.
        for (std::size_t index = 0; index < core_->capacity; ++index) {
            detail::ActivityCore::Slot& slot = core_->slots[index];
            if (slot.id.load(std::memory_order_relaxed) != 0 && slot.reason == reason &&
                slot.holders.load(std::memory_order_relaxed) != 0) {
                slot_id = slot.id.load(std::memory_order_relaxed);
                slot.holders.fetch_add(1, std::memory_order_relaxed);
                break;
            }
        }
        if (slot_id == 0) {
            for (std::size_t index = 0; index < core_->capacity; ++index) {
                detail::ActivityCore::Slot& slot = core_->slots[index];
                if (slot.id.load(std::memory_order_relaxed) == 0) {
                    slot_id = next_id_++;
                    if (slot_id == 0) {
                        slot_id = next_id_++; // wrapped past 0 after ~2^64 holds; never emit 0
                    }
                    slot.reason = reason;
                    slot.holders.store(1, std::memory_order_relaxed);
                    slot.id.store(slot_id, std::memory_order_release);
                    break;
                }
            }
        }
        if (slot_id == 0) {
            publish_refused(metrics_, refused_metric_,
                            core_->refused.fetch_add(1, std::memory_order_relaxed) + 1);
            return {};
        }
        // (Incrementing the total before the bump would instead let `has_active()` read
        // non-zero for a refusal that never took a slot - the worse lie for the park decision.)
        core_->total.fetch_add(1, std::memory_order_relaxed);
    }
    core_->acquires.fetch_add(1, std::memory_order_relaxed);
    publish_gauges();
    return ActivityGuard(core_, slot_id, reason);
}

void ActivityGuard::release() noexcept {
    if (core_ == nullptr || id_ == 0) {
        return;
    }
    const std::uint64_t released_id = id_;
    id_ = 0;
    reason_ = {};
    std::shared_ptr<detail::ActivityCore> core = std::move(core_);

    const std::size_t index = slot_for_id(*core, released_id);
    if (index != core->capacity) {
        detail::ActivityCore::Slot& slot = core->slots[index];
        const std::uint32_t before = slot.holders.fetch_sub(1, std::memory_order_relaxed);
        if (before == 1) {
            // Last holder: free the stamp for reuse. An acquire of the same reason may have
            // joined the slot between the decrement above and this lock, so free it only while
            // it still has no holder; that holder's own last release frees it later.
            const std::lock_guard<std::mutex> lock(core->mutex);
            if (slot.id.load(std::memory_order_relaxed) == released_id &&
                slot.holders.load(std::memory_order_relaxed) == 0) {
                slot.id.store(0, std::memory_order_release);
                slot.reason = {};
            }
        }
    }
    // Holder dropped before the total (the acquire ordering, mirrored): `has_active()` can
    // only lag the slot count by this one store, never lead it.
    core->total.fetch_sub(1, std::memory_order_relaxed);
    core->releases.fetch_add(1, std::memory_order_relaxed);
    if (core->metered.load(std::memory_order_acquire)) {
        const std::lock_guard<std::mutex> lock(core->mutex);
        if (core->metrics != nullptr) {
            core->metrics->set(core->active_metric, core->total.load(std::memory_order_relaxed));
        }
    }
}

std::size_t ActivityRegistry::held_slots() const noexcept {
    const std::lock_guard<std::mutex> lock(core_->mutex);
    std::size_t held = 0;
    for (std::size_t index = 0; index < core_->capacity; ++index) {
        if (core_->slots[index].holders.load(std::memory_order_relaxed) != 0) {
            ++held;
        }
    }
    return held;
}

ActivitySnapshot ActivityRegistry::snapshot(ActivityReasonCount* reasons,
                                            std::size_t reasons_size) const noexcept {
    ActivitySnapshot result;
    result.capacity = core_->capacity;
    result.active_count = core_->total.load(std::memory_order_relaxed);
    const std::lock_guard<std::mutex> lock(core_->mutex);
    std::size_t distinct = 0;
    for (std::size_t index = 0; index < core_->capacity; ++index) {
        const detail::ActivityCore::Slot& slot = core_->slots[index];
        const std::uint32_t holders = slot.holders.load(std::memory_order_relaxed);
        if (holders == 0) {
            continue;
        }
        // Acquire prefers a shared slot per reason, so equal names normally already sit in one
        // slot; the merge below also folds the transient case (a slot freed and re-stamped
        // with the same reason while an older holder still counts) - one bounded scan over
        // the copied prefix, capacity-bounded.
        bool merged = false;
        const std::size_t limit = std::min(distinct, reasons_size);
        for (std::size_t seen = 0; seen < limit; ++seen) {
            if (reasons != nullptr && reasons[seen].reason == slot.reason) {
                reasons[seen].holders += holders;
                merged = true;
                break;
            }
        }
        if (merged) {
            continue;
        }
        if (reasons != nullptr && distinct < reasons_size) {
            reasons[distinct] = ActivityReasonCount{slot.reason, holders};
        }
        ++distinct;
    }
    result.reason_count = distinct;
    return result;
}

std::uint32_t ActivityRegistry::emit_diagnostic() const {
    if (logger_ == nullptr) {
        return 0;
    }
    // Bounded stack buffer (the table capacity sizes it; a diagnostics call is cold, so the
    // one stack array is fine - but capacity is caller-chosen, so fold instead of trusting a
    // fixed bound: same fold as snapshot(), copying only the first entries).
    constexpr std::size_t kFoldedReasons = 8;
    ActivityReasonCount folded[kFoldedReasons];
    const ActivitySnapshot snap = snapshot(folded, kFoldedReasons);
    std::string message = "TESSERA_ACTIVITY: active=";
    message += std::to_string(snap.active_count);
    message += " reasons=";
    message += std::to_string(snap.reason_count);
    const std::size_t shown = std::min(snap.reason_count, kFoldedReasons);
    for (std::size_t index = 0; index < shown; ++index) {
        message += " ";
        message += folded[index].reason;
        message += "=";
        message += std::to_string(folded[index].holders);
    }
    if (snap.reason_count > shown) {
        message += " ...";
    }
    message += " refused=";
    message += std::to_string(core_->refused.load(std::memory_order_relaxed));
    diagnostics::LogRecord record;
    record.level = diagnostics::LogLevel::Info;
    record.category = diagnostics::LogCategory::App;
    record.message = std::move(message);
    return logger_->log(std::move(record)) ? 1U : 0U;
}

} // namespace tessera::app
