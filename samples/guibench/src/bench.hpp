// SPDX-License-Identifier: MIT
//
// guibench --bench: the interaction probes of main.cpp, in their own unit.
#pragma once

#include "dashboard_service.hpp"

#include "tessera/app/window.hpp"

#include <string>

namespace guibench {

// For each scenario, N times apply one input-equivalent service call (or a synthetic pointer or
// wheel event) and time the wall clock and the UI thread's CPU until the first presented frame:
// the framework's cost plus the submit, not the display. `only` names one scenario (for a
// profiler); empty runs all. A line "bench-begin NAME iterations=N" follows the warm-up iteration
// and "bench-end NAME" the last, so a profiler can count exactly the timed iterations. Prints the
// median of N per scenario; the first run is a warm-up.
void run_bench(tessera::app::WindowHost& host, DashboardService& service, int count,
               const std::string& only);

} // namespace guibench
