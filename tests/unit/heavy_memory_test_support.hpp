// SPDX-License-Identifier: MIT
//
// The shared harness of the heavy-memory suite (docs/specs/heavy-memory-v1.md sections 4, 5, 7,
// 9). Header-only: the suite is split across `heavy_budget_tests.cpp`,
// `pressure_registry_tests.cpp` and `capture_pressure_host_tests.cpp` because each TU has to stay
// inside the file-size budget, and the failure counter is shared so one binary carries one exit
// code.

#pragma once

#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace heavy_memory_test {

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
    return condition;
}

inline void note_case(std::string_view name) {
    tessera::testing::err() << "case: " << name << "\n";
}

} // namespace heavy_memory_test
