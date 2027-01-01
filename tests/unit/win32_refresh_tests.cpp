// SPDX-License-Identifier: MIT
//
// The Dynamic Refresh Rate correction, without a display.

#include "window_refresh_win.hpp"

#include <cmath>
#include <iostream>

namespace {

int failures = 0;

void expect_hz(double actual, double expected, const char* what) {
    if (std::abs(actual - expected) > 1.0e-6) {
        std::cerr << "FAIL: " << what << ": " << actual << " != " << expected << '\n';
        ++failures;
    }
}

} // namespace

int main() {
    using tessera::hal::dynamic_refresh_hz;
    expect_hz(dynamic_refresh_hz(60.0, true, 180, 1), 180.0, "boosted path reads the signal");
    expect_hz(dynamic_refresh_hz(60.0, true, 180000, 1001), 180000.0 / 1001.0, "fractional rate");
    expect_hz(dynamic_refresh_hz(60.0, false, 180, 1), 60.0, "no DRR keeps the reported rate");
    expect_hz(dynamic_refresh_hz(60.0, true, 180, 0), 60.0, "a zero denominator is ignored");
    expect_hz(dynamic_refresh_hz(144.0, true, 60, 1), 144.0, "a slower signal is ignored");
    expect_hz(tessera::hal::query_win32_refresh_hz(L"no such display", 75.0), 75.0,
              "an unknown display keeps the reported rate");
    return failures == 0 ? 0 : 1;
}
