// SPDX-License-Identifier: MIT
//
// Opt-in test telemetry (docs/design/testing.md, section 12.2). When the environment variable
// TESSERA_TEST_TELEMETRY names a file, `expect.hpp` appends one JSON line to it per `note_case` and
// per failure:
//
//   {"event":"case","case":"name","cases":3,"failures":0,"ms":12,"pid":4242}
//
// The record travels the same path as the engine's own diagnostics: a tessera::diagnostics::Logger
// forwards a LogRecord to a sink, and the two counters are a MetricsRegistry. Unset (the default),
// nothing is read, opened or timed, and the output of a test is byte-for-byte what it was. The
// environment is read in this library only; no assertion may depend on it. The monotonic clock is
// sampled only on the enabled path.
//
// Implemented in tessera_testing (src/testing/telemetry.cpp).

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::testing {

// One telemetry line, without the trailing newline. Pure and deterministic, so the format is
// testable without a clock or a pid. `event` is "case" or "failure".
[[nodiscard]] std::string format_telemetry_line(std::string_view event, std::string_view case_name,
                                                std::uint64_t cases, std::uint64_t failures,
                                                std::uint64_t ms, std::uint64_t pid);

// Points telemetry at `path` (append) instead of the environment, or disables it with nullptr.
// For the writer's own test; a test binary normally sets only the variable.
void telemetry_configure(const char* path);

// Called by expect.hpp. No-ops unless telemetry is enabled.
void telemetry_note_case(std::string_view name);
void telemetry_note_failure();

} // namespace tessera::testing
