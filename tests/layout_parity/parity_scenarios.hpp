// SPDX-License-Identifier: MIT
//
// Large-list scenarios and the node ledger (ADR-143 section 5, items 3, 4 and 6; section 6.1): the
// 3,000-row list of ADR-123/125 laid out first, steady, with a few rows edited, resized, inserted,
// removed and reordered, with and without display: contents hosts. They record the engine's work
// counters, so "no pass over untouched rows" and "a clean frame runs nothing" are numbers a later
// engine is held to, and the live node count and node size of the layout store.

#pragma once

#include "parity_baseline.hpp"
#include "parity_driver.hpp"

#include <string>
#include <vector>

namespace tessera::layout_parity {

void run_list_scenarios(const DriverFactory& factory, Baseline& baseline,
                        std::vector<std::string>& problems);

} // namespace tessera::layout_parity
