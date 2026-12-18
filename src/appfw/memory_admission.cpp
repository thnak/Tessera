// SPDX-License-Identifier: MIT
//
// `ResourceAdmission` implementation (docs/specs/heavy-memory-v1.md section 4.4). See the
// header for the policy table. The shapes that matter:
//
//   * admission is a fixed-table lookup against running admitted sums — registering a 512 MB
//     envelope costs one slot, and the sums are plain integers the manager maintains;
//   * live figures come from the admitted services' tracker atomics at checkpoint time only;
//   * every refusal is one error value, one counter, one diagnostic line (names/sizes only).

#include "tessera/appfw/memory_admission.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"

#include <algorithm>
#include <limits>
#include <string>
#include <utility>

namespace tessera::appfw {
namespace {

// Overflow-checked add for the admitted sums: a declaration near 2^64 refuses against the wall
// below it rather than wrapping the sum under the capacity.
[[nodiscard]] bool checked_add(std::uint64_t a, std::uint64_t b, std::uint64_t& out) noexcept {
    out = a + b;
    return out >= a;
}

} // namespace

ResourceAdmission::ResourceAdmission(ResourceAdmissionConfig config, diagnostics::Logger* logger,
                                     diagnostics::MetricsRegistry* metrics)
    : config_(config),
      logger_(logger),
      metrics_(metrics) {
    capacity_ = std::max<std::size_t>(config_.capacity, 1);
    slots_ = std::make_unique<Slot[]>(capacity_);
    if (metrics_ != nullptr) {
        refusals_metric_ = metrics_->add_counter("heavy.admission.refusals");
    }
}

ResourceAdmission::~ResourceAdmission() {
    // Tokens that outlive the manager detach (their `release()` becomes a no-op), the
    // `PressureRegistration` rule: null the ids so a late release cannot unlink freed slots.
    for (std::size_t index = 0; index < capacity_; ++index) {
        slots_[index].id = 0;
        slots_[index].used = false;
        slots_[index].name = {};
        slots_[index].declaration = {};
        slots_[index].tracker = nullptr;
    }
}

std::expected<AdmissionToken, AdmissionError>
ResourceAdmission::admit(std::string_view service_name, const MemoryDeclaration& declaration,
                         HeavyBudgetTracker* tracker) {
    AdmissionError error;
    if (service_name.empty() || declaration.empty() || !declaration.priority_consistent()) {
        error = AdmissionError{AdmissionErrorKind::InvalidDeclaration, service_name, 0, 0, 0};
        note_refusal(error);
        return std::unexpected(error);
    }
    for (std::size_t index = 0; index < capacity_; ++index) {
        if (slots_[index].used && slots_[index].name == service_name) {
            error = AdmissionError{AdmissionErrorKind::DuplicateService, service_name,
                                   declaration.essential_bytes, 0, 0};
            note_refusal(error);
            return std::unexpected(error);
        }
    }
    if (count_ >= capacity_) {
        error = AdmissionError{AdmissionErrorKind::CapacityExceeded, service_name,
                               declaration.worst_case_envelope_bytes(), 0,
                               static_cast<std::uint64_t>(capacity_)};
        note_refusal(error);
        return std::unexpected(error);
    }

    const AdmissionTotals current = totals();
    // Wall 1 (strict): essential. Only when the host configured a capacity.
    if (config_.essential_capacity_bytes != 0) {
        std::uint64_t projected = 0;
        if (!checked_add(current.admitted_essential_bytes, declaration.essential_bytes,
                         projected) ||
            projected > config_.essential_capacity_bytes) {
            error = AdmissionError{AdmissionErrorKind::EssentialCapacity, service_name,
                                   declaration.essential_bytes, current.admitted_essential_bytes,
                                   config_.essential_capacity_bytes};
            note_refusal(error);
            return std::unexpected(error);
        }
    }
    // Wall 2 (envelope, with reclaimable overcommit): two checks, per the header policy table.
    // (a) the projected *baseline* (essential+reclaimable sums) may reach the envelope scaled
    // by the reclaimable overcommit; (b) this declaration's *own* worst-case envelope must fit
    // the envelope capacity minus the admitted essential+transient sums — i.e. a service's
    // transient peak is guaranteed against the envelope only after every admitted essential and
    // transient is reserved, while admitted reclaimable (releasable by definition) does not
    // block it. A transient past (b) refuses even when (a) would admit it as reclaimable; the
    // honest redeclare is reclaimable, which (a) admits optimistically (header).
    if (config_.envelope_capacity_bytes != 0) {
        const std::uint64_t permille = config_.reclaimable_overcommit_permille;
        // envelope * permille / 1000, computed overflow-safely.
        const std::uint64_t scaled_baseline_limit =
            config_.envelope_capacity_bytes > std::numeric_limits<std::uint64_t>::max() / 1000
                ? std::numeric_limits<std::uint64_t>::max()
                : (config_.envelope_capacity_bytes * permille) / 1000;
        std::uint64_t essential_sum = 0;
        std::uint64_t reclaimable_sum = 0;
        std::uint64_t transient_sum = 0;
        std::uint64_t baseline_sum = 0;
        std::uint64_t envelope_sum = 0;
        const bool sums_ok = checked_add(current.admitted_essential_bytes,
                                         declaration.essential_bytes, essential_sum) &&
                             checked_add(current.admitted_reclaimable_bytes,
                                         declaration.reclaimable_bytes, reclaimable_sum) &&
                             checked_add(current.admitted_transient_peak_bytes,
                                         declaration.transient_peak_bytes, transient_sum) &&
                             checked_add(essential_sum, reclaimable_sum, baseline_sum) &&
                             checked_add(baseline_sum, transient_sum, envelope_sum);
        // Check (b): projected essential+transient sums plus THIS declaration's reclaimable
        // must fit the envelope. Equivalently: envelope_sum - admitted_reclaimable_sum <=
        // capacity. Admitted reclaimable never blocks a transient (pressure frees it first);
        // this declaration's own reclaimable does, because it is resident baseline.
        const bool envelope_fits =
            sums_ok && (envelope_sum - reclaimable_sum) <= config_.envelope_capacity_bytes;
        if (!sums_ok || baseline_sum > scaled_baseline_limit || !envelope_fits) {
            error =
                AdmissionError{AdmissionErrorKind::EnvelopeCapacity, service_name,
                               declaration.worst_case_envelope_bytes(),
                               current.admitted_envelope_bytes, config_.envelope_capacity_bytes};
            note_refusal(error);
            return std::unexpected(error);
        }
    }

    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (!slot.used) {
            slot.used = true;
            slot.id = next_id_++;
            slot.name = service_name;
            slot.declaration = declaration;
            slot.tracker = tracker;
            ++count_;
            return AdmissionToken{this, slot.id, tracker};
        }
    }
    error = AdmissionError{AdmissionErrorKind::CapacityExceeded, service_name,
                           declaration.worst_case_envelope_bytes(), current.admitted_envelope_bytes,
                           static_cast<std::uint64_t>(capacity_)};
    note_refusal(error);
    return std::unexpected(error);
}

bool ResourceAdmission::attach_tracker(const AdmissionToken& token,
                                       HeavyBudgetTracker* tracker) noexcept {
    if (!token.active()) {
        return false;
    }
    for (std::size_t index = 0; index < capacity_; ++index) {
        if (slots_[index].used && slots_[index].id == token.id_) {
            slots_[index].tracker = tracker;
            return true;
        }
    }
    return false;
}

std::unique_ptr<HeavyBudgetTracker>
ResourceAdmission::make_tracker(const MemoryDeclaration& declaration) {
    return std::make_unique<HeavyBudgetTracker>(declaration.budget);
}

AdmissionTotals ResourceAdmission::totals() const {
    AdmissionTotals totals;
    for (std::size_t index = 0; index < capacity_; ++index) {
        const Slot& slot = slots_[index];
        if (!slot.used) {
            continue;
        }
        ++totals.admitted_count;
        totals.admitted_essential_bytes += slot.declaration.essential_bytes;
        totals.admitted_reclaimable_bytes += slot.declaration.reclaimable_bytes;
        totals.admitted_transient_peak_bytes += slot.declaration.transient_peak_bytes;
        totals.admitted_envelope_bytes += slot.declaration.worst_case_envelope_bytes();
        if (slot.tracker != nullptr) {
            const HeavyCounters counters = slot.tracker->snapshot();
            // Live class split from the tracker: the arena/pinned/vendor byte fields are the
            // service's resident working set (essential + reclaimable live, indistinguishable
            // per-field), the peak is its transient high-water. The checkpoint rule applies:
            // each field read atomically, the sum a sample, not a cut.
            std::uint64_t live = 0;
            for (std::size_t field = 0; field < kHeavyBudgetFieldCount; ++field) {
                if (static_cast<HeavyBudgetField>(field) == HeavyBudgetField::Leases) {
                    continue;
                }
                live += counters.live_bytes(static_cast<HeavyBudgetField>(field));
            }
            totals.live_essential_bytes += live;
            totals.live_total_bytes += live;
            totals.live_transient_peak_bytes += counters.peak_bytes;
            totals.live_gpu_bytes += counters.live_bytes(HeavyBudgetField::GpuBytes);
        }
    }
    totals.live_reclaimable_bytes = totals.live_total_bytes;
    return totals;
}

std::uint64_t ResourceAdmission::essential_headroom_bytes() const noexcept {
    if (config_.essential_capacity_bytes == 0) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    std::uint64_t admitted = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        if (slots_[index].used) {
            admitted += slots_[index].declaration.essential_bytes;
        }
    }
    return config_.essential_capacity_bytes > admitted ? config_.essential_capacity_bytes - admitted
                                                       : 0;
}

std::uint64_t ResourceAdmission::envelope_headroom_bytes() const noexcept {
    if (config_.envelope_capacity_bytes == 0) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    std::uint64_t admitted = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        if (slots_[index].used) {
            admitted += slots_[index].declaration.worst_case_envelope_bytes();
        }
    }
    return config_.envelope_capacity_bytes > admitted ? config_.envelope_capacity_bytes - admitted
                                                      : 0;
}

bool ResourceAdmission::release_id(std::uint64_t id) noexcept {
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (slot.used && slot.id == id) {
            slot.used = false;
            slot.id = 0;
            slot.name = {};
            slot.declaration = {};
            slot.tracker = nullptr;
            --count_;
            return true;
        }
    }
    return false;
}

void ResourceAdmission::note_refusal(const AdmissionError& error) {
    refusals_[static_cast<std::size_t>(error.kind)].fetch_add(1, std::memory_order_relaxed);
    if (metrics_ != nullptr) {
        metrics_->increment(refusals_metric_, 1);
    }
    emit_diagnostic(error);
}

void ResourceAdmission::emit_diagnostic(const AdmissionError& error) {
    if (logger_ == nullptr) {
        return;
    }
    // Names and sizes only (spec section 8): the service, the refusing wall, and the figures
    // that were compared.
    std::string message = "TESSERA_HEAVY_ADMISSION_REFUSED: service=";
    message += error.service_name;
    message += " kind=";
    message += admission_error_kind_name(error.kind);
    message += " requested_bytes=";
    message += std::to_string(error.requested_bytes);
    message += " admitted_bytes=";
    message += std::to_string(error.admitted_total_bytes);
    message += " capacity_bytes=";
    message += std::to_string(error.capacity_bytes);
    diagnostics::LogRecord record;
    record.level = diagnostics::LogLevel::Warn;
    record.category = diagnostics::LogCategory::Memory;
    record.message = std::move(message);
    if (logger_->log(std::move(record))) {
        diagnostics_emitted_.fetch_add(1, std::memory_order_relaxed);
    }
}

void AdmissionToken::release() noexcept {
    if (manager_ != nullptr) {
        (void)manager_->release_id(id_);
    }
    manager_ = nullptr;
    id_ = 0;
    tracker_ = nullptr;
}

} // namespace tessera::appfw
