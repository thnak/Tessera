// SPDX-License-Identifier: MIT

#pragma once

// Shared expect/note_case harness for the custom_element suites (local, like the
// canvas suites: these targets live under src/ and may not link tessera_testing,
// issue #454; testing/expect.hpp needs telemetry_note_* from that library).

#include "tessera/testing/err_stream.hpp"

namespace custom_element_test {

inline int g_failures = 0;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++g_failures;
    }
    return condition;
}

inline void note_case(const char* name) {
    tessera::testing::err() << "case: " << name << "\n";
}

} // namespace custom_element_test
