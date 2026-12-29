// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::app {

// When a running app tells the updater it is healthy (updates-and-distribution-v1.md section 6.5).
// An applied update that is never reported is rolled back at the third launch. The report does
// nothing in an install that does not update itself.
enum class HealthReport : std::uint8_t {
    AfterFirstFrame, // by the window driver, once a frame has been presented
    Manual,          // by the app, with WindowDevice or WindowHost::report_healthy()
};

} // namespace tessera::app
