// SPDX-License-Identifier: MIT
//
// `PressureResumeResult`: the outcome of one automatic-recovery offer from `PressureRegistry`
// (docs/specs/heavy-memory-v1.md section 7; ADR-138 section 9.1). The registry returns it from
// `PressureRegistry::resume_one`; the `PressureDetector` turns `Refused` into the one structured
// diagnostic and counts it. Names and sizes only - never payload.

#pragma once

#include "tessera/appfw/pressure_registry.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::appfw {

// What one resume offer did. `None` = no paused sink is in the resume-eligible state at this
// level; `Deferred` = a paused candidate exists but its backoff window has not elapsed;
// `Resumed` = the sink's callback returned true and it is Active again; `Refused` = the callback
// returned false (re-admission refused or reload failed) and the sink stays Paused.
enum class PressureResumeOutcome : std::uint8_t {
    None,
    Deferred,
    Resumed,
    Refused,
};

[[nodiscard]] constexpr std::string_view
pressure_resume_outcome_name(PressureResumeOutcome outcome) noexcept {
    switch (outcome) {
    case PressureResumeOutcome::None:
        return "none";
    case PressureResumeOutcome::Deferred:
        return "deferred";
    case PressureResumeOutcome::Resumed:
        return "resumed";
    case PressureResumeOutcome::Refused:
        return "refused";
    }
    return "unknown";
}

struct PressureResumeResult {
    PressureResumeOutcome outcome = PressureResumeOutcome::None;
    // The rung that paused the sink, passed to `PressureSink::resume` (PauseAndRelease today).
    ReclaimRung previous = ReclaimRung::None;
    // The backoff delay installed by a refusal; 0 otherwise.
    double backoff_seconds = 0.0;
    // The sink's name, copied only on a refusal for the detector's diagnostic line.
    std::string sink_name;

    [[nodiscard]] bool resumed() const noexcept {
        return outcome == PressureResumeOutcome::Resumed;
    }
    [[nodiscard]] bool refused() const noexcept {
        return outcome == PressureResumeOutcome::Refused;
    }
};

} // namespace tessera::appfw
