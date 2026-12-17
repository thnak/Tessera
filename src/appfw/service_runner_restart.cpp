// SPDX-License-Identifier: MIT
//
// Per-service stop/restart (ADR-138 section 9.2, issue #1788). These transitions run outside the
// ordered whole-runner sequences, one service at a time, but share the same bridge, generation,
// cancellation and deadline machinery as `service_runner_sequence.cpp`.
//
// Rules implemented here:
//   * only `required == false && restartable == true` services are eligible; anything else is an
//     error value, never an exception;
//   * stop: Started -> Stopping -> Stopped (or Abandoned when the stop deadline expires; Abandoned
//     stays terminal for this run);
//   * restart: Started stops first, then admission is re-run before Starting -> Started; a service
//     already Stopped (or Failed after a refused admission) starts directly; refusal is that
//     service's Failed start, not an app failure;
//   * admission is owned per slot: admit before every start, release at Stopped or a failed start.

#include "service_runner_impl.hpp"

#include <utility>

namespace tessera::appfw {

bool detail::RunnerState::ensure_admitted(std::size_t slot) {
    Slot& entry = slots[slot];
    if (config.admission == nullptr || entry.admission_declaration.empty()) {
        return true;
    }
    if (entry.admission_token.active()) {
        return true;
    }
    const std::string_view name = entry.admission_name.empty()
                                      ? std::string_view{entry.admission_label}
                                      : entry.admission_name;
    auto admitted = config.admission->admit(name, entry.admission_declaration);
    if (!admitted) {
        return false;
    }
    entry.admission_token = std::move(*admitted);
    return true;
}

void detail::RunnerState::release_admission(std::size_t slot) noexcept {
    slots[slot].admission_token.release();
}

void detail::RunnerState::publish_availability(std::size_t slot, ServiceState state) noexcept {
    if (slots[slot].availability != nullptr) {
        slots[slot].availability->set_available(state == ServiceState::Started);
    }
}

bool detail::RunnerState::start_single(std::size_t slot) {
    if (!ensure_admitted(slot)) {
        mark_start_failed(slot);
        operation = Operation::None;
        return false;
    }
    operation = Operation::RestartStart;
    sequence_deadline = kInfinite;
    if (!publish_start(slot)) {
        mark_start_failed(slot);
        operation = Operation::None;
        return false;
    }
    return true;
}

std::expected<void, ServiceError> detail::RunnerState::stop_service(ServiceId id) {
    const std::size_t slot = find_slot(id);
    if (slot == kNoSlot) {
        return std::unexpected(ServiceError{ServiceErrorCode::UnknownService, id, {}});
    }
    if (!prepared) {
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
    }
    Slot& entry = slots[slot];
    if (entry.required) {
        return std::unexpected(ServiceError{ServiceErrorCode::RequiredService, id, {}});
    }
    if (!entry.restartable) {
        return std::unexpected(ServiceError{ServiceErrorCode::NotRestartable, id, {}});
    }
    if ((phase != ServicePhase::Running && phase != ServicePhase::Failed) ||
        operation != Operation::None || inflight != kNoSlot) {
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
    }
    if (entry.state != ServiceState::Started) {
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
    }
    sequence_deadline = kInfinite;
    operation = Operation::StopOne;
    if (!publish_stop(slot)) {
        // The queue refused the first resume: the stop never ran, so it is an unconfirmed stop
        // (Abandoned), matching the whole-runner sequence's rule.
        entry.state = ServiceState::Abandoned;
        publish_availability(slot, entry.state);
        ++stats.abandoned;
        operation = Operation::None;
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
    }
    return {};
}

std::expected<void, ServiceError> detail::RunnerState::restart_service(ServiceId id) {
    const std::size_t slot = find_slot(id);
    if (slot == kNoSlot) {
        return std::unexpected(ServiceError{ServiceErrorCode::UnknownService, id, {}});
    }
    if (!prepared) {
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
    }
    Slot& entry = slots[slot];
    if (entry.required) {
        return std::unexpected(ServiceError{ServiceErrorCode::RequiredService, id, {}});
    }
    if (!entry.restartable) {
        return std::unexpected(ServiceError{ServiceErrorCode::NotRestartable, id, {}});
    }
    if ((phase != ServicePhase::Running && phase != ServicePhase::Failed) ||
        operation != Operation::None || inflight != kNoSlot) {
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
    }
    if (entry.state == ServiceState::Started) {
        // Restart of a running service stops it first; the stop report re-runs admission and
        // starts it again.
        sequence_deadline = kInfinite;
        operation = Operation::RestartStop;
        if (!publish_stop(slot)) {
            entry.state = ServiceState::Abandoned;
            publish_availability(slot, entry.state);
            ++stats.abandoned;
            operation = Operation::None;
            return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
        }
        return {};
    }
    if (entry.state == ServiceState::Stopped || entry.state == ServiceState::Failed) {
        sequence_deadline = kInfinite;
        // A refused admission or rejected queue post becomes the service's Failed start; the
        // call itself is still an accepted restart request.
        (void)start_single(slot);
        return {};
    }
    // Registered (never started), Starting/Stopping (in flight), or Abandoned (terminal).
    return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, id, {}});
}

} // namespace tessera::appfw
