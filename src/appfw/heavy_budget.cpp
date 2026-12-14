// SPDX-License-Identifier: MIT
//
// `HeavyBudgetTracker` (docs/specs/heavy-memory-v1.md sections 4 and 5). See the header for the
// contract. The reservation loop is a compare-exchange on the field's live figure: it either
// charges in full or refuses, with no intermediate state another thread can observe, and it never
// waits - a lost race retries the arithmetic, which is bounded by contention, not by a condition
// variable.

#include "tessera/appfw/heavy_budget.hpp"

#include <algorithm>

namespace tessera::appfw {

HeavyBudgetTracker::HeavyBudgetTracker(HeavyBudget budget)
    : budget_cpu_pinned_{budget.cpu_pinned_bytes},
      budget_cpu_arena_{budget.cpu_arena_bytes},
      budget_gpu_{budget.gpu_bytes},
      budget_vendor_{budget.vendor_bytes},
      budget_max_leases_{budget.max_leases} {}

std::expected<void, HeavyBudgetError> HeavyBudgetTracker::set_budget(const HeavyBudget& next) {
    // Refuse a cap below live, field by field: the first such field names the refusal. An
    // unbudgeted next field (0) accepts any live figure, matching `reserve`'s rule.
    for (std::size_t index = 0; index < kHeavyBudgetFieldCount; ++index) {
        const auto field = static_cast<HeavyBudgetField>(index);
        const std::uint64_t cap = next.limit(field);
        if (cap != 0) {
            const std::uint64_t held = live_[index].load(std::memory_order_acquire);
            if (cap < held) {
                return std::unexpected(
                    HeavyBudgetError{HeavyBudgetErrorKind::InvalidAmount, field, cap, held, cap});
            }
        }
    }
    for (std::size_t index = 0; index < kHeavyBudgetFieldCount; ++index) {
        budget_limit_store(static_cast<HeavyBudgetField>(index),
                           next.limit(static_cast<HeavyBudgetField>(index)));
    }
    return {};
}

namespace {

[[nodiscard]] std::size_t field_index(HeavyBudgetField field) noexcept {
    return static_cast<std::size_t>(field);
}

} // namespace

std::expected<void, HeavyBudgetError> HeavyBudgetTracker::reserve(HeavyBudgetField field,
                                                                  std::uint64_t bytes) {
    const std::size_t index = field_index(field);
    if (bytes == 0) {
        return std::unexpected(HeavyBudgetError{HeavyBudgetErrorKind::InvalidAmount, field, bytes,
                                                live_[index].load(std::memory_order_acquire),
                                                budget_limit_load(field)});
    }
    const std::uint64_t limit = budget_limit_load(field);
    std::uint64_t current = live_[index].load(std::memory_order_acquire);
    while (true) {
        // Overflow-safe form of `current + bytes > limit`: a request near 2^64 must refuse, not
        // wrap under the cap.
        if (limit != 0 && (bytes > limit || current > limit - bytes)) {
            ++rejected_;
            const HeavyBudgetError error{HeavyBudgetErrorKind::BudgetExceeded, field, bytes,
                                         current, limit};
            refusal_requested_.store(error.requested, std::memory_order_relaxed);
            refusal_live_.store(error.live, std::memory_order_relaxed);
            refusal_limit_.store(error.limit, std::memory_order_relaxed);
            refusal_meta_.store(
                (static_cast<std::uint64_t>(static_cast<std::uint8_t>(error.kind)) |
                 (static_cast<std::uint64_t>(static_cast<std::uint8_t>(error.field)) << 8ULL)),
                std::memory_order_release);
            // The refusal hook (pressure detection, spec section 7) runs last, after every
            // counter and the refusal record are visible, and only for this `BudgetExceeded`
            // path: the `InvalidAmount` returns above are caller bugs and never escalate.
            notify_refusal(error);
            return std::unexpected(error);
        }
        const std::uint64_t next = current + bytes;
        if (live_[index].compare_exchange_weak(current, next, std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
            // Raise the peak with a max-CAS loop. `next` is a value this thread just installed,
            // so the peak converges without a lock and without allocating.
            std::uint64_t seen_peak = peak_[index].load(std::memory_order_acquire);
            while (seen_peak < next &&
                   !peak_[index].compare_exchange_weak(seen_peak, next, std::memory_order_acq_rel,
                                                       std::memory_order_acquire)) {
            }
            // Retention observability (see the header): report after live and peak both moved, so
            // a hook reading `snapshot()` sees the reserve complete. `next` is this thread's own
            // installed figure, exact even under contention.
            notify_retention(RetentionEvent{RetentionKind::Reserved, field, bytes, next});
            return {};
        }
    }
}

std::expected<void, HeavyBudgetError> HeavyBudgetTracker::release(HeavyBudgetField field,
                                                                  std::uint64_t bytes) {
    const std::size_t index = field_index(field);
    if (bytes == 0) {
        return std::unexpected(HeavyBudgetError{HeavyBudgetErrorKind::InvalidAmount, field, bytes,
                                                live_[index].load(std::memory_order_acquire),
                                                budget_limit_load(field)});
    }
    std::uint64_t current = live_[index].load(std::memory_order_acquire);
    while (true) {
        if (bytes > current) {
            return std::unexpected(HeavyBudgetError{HeavyBudgetErrorKind::InvalidAmount, field,
                                                    bytes, current, budget_limit_load(field)});
        }
        if (live_[index].compare_exchange_weak(current, current - bytes, std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
            notify_retention(
                RetentionEvent{RetentionKind::Released, field, bytes, current - bytes});
            return {};
        }
    }
}

HeavyBudgetError HeavyBudgetTracker::last_refusal() const noexcept {
    const std::uint64_t meta = refusal_meta_.load(std::memory_order_acquire);
    HeavyBudgetError error;
    error.kind = static_cast<HeavyBudgetErrorKind>(static_cast<std::uint8_t>(meta & 0xFFULL));
    error.field =
        static_cast<HeavyBudgetField>(static_cast<std::uint8_t>((meta >> 8ULL) & 0xFFULL));
    error.requested = refusal_requested_.load(std::memory_order_relaxed);
    error.live = refusal_live_.load(std::memory_order_relaxed);
    error.limit = refusal_limit_.load(std::memory_order_relaxed);
    return error;
}

HeavyCounters HeavyBudgetTracker::snapshot() const noexcept {
    HeavyCounters counters;
    for (std::size_t index = 0; index < kHeavyBudgetFieldCount; ++index) {
        counters.live[index] = live_[index].load(std::memory_order_acquire);
        counters.peak[index] = peak_[index].load(std::memory_order_acquire);
    }
    const auto lease_index = field_index(HeavyBudgetField::Leases);
    // `peak_bytes` spans the byte fields only: a slot count is not bytes, and summing it into a
    // byte figure would corrupt the high-water mark diagnostics read.
    counters.peak_bytes = std::max({counters.peak[field_index(HeavyBudgetField::CpuPinnedBytes)],
                                    counters.peak[field_index(HeavyBudgetField::CpuArenaBytes)],
                                    counters.peak[field_index(HeavyBudgetField::GpuBytes)],
                                    counters.peak[field_index(HeavyBudgetField::VendorBytes)]});
    counters.outstanding_leases = counters.live[lease_index];
    counters.allocations_rejected = rejected_.load(std::memory_order_acquire);
    counters.copies_per_frame = copies_per_frame_.load(std::memory_order_relaxed);
    counters.upload_bytes = upload_bytes_.load(std::memory_order_relaxed);
    return counters;
}

} // namespace tessera::appfw
