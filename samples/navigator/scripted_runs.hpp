// SPDX-License-Identifier: MIT
//
// The navigator sample's scripted real-clock and stress runs (scripted_runs.cpp).

#pragma once

#include <string>

namespace nav_demo {

// --stress OUT_DIR: cards, Back and Next at varying moments on a manual clock, mid-transition too.
int run_stress(const std::string& out_dir);
// --live OUT_DIR: the same taps on the real clock, then a settle period that must go idle.
int run_live(const std::string& out_dir);
// --hammer OUT_DIR TAPS: TAPS clicks on Next 2-120 ms apart, then one more must still navigate.
int run_hammer(const std::string& out_dir, int count);

} // namespace nav_demo
