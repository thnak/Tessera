// SPDX-License-Identifier: MIT
//
// The corpus runner: lays every case out through a Driver, checks the retained path against the
// from-scratch path, and renders the snapshot text and the work baselines.

#pragma once

#include "parity_baseline.hpp"
#include "parity_corpus.hpp"
#include "parity_driver.hpp"

#include <string>
#include <vector>

namespace tessera::layout_parity {

// Renders one group to its snapshot text. For every case it lays frame 0 out from scratch and every
// later frame through `update`, appending a line to `problems` whenever an update differs from a
// from-scratch layout of the same frame. Records work into `baseline` under
// "<group>.<case>.cold" and "<group>.<case>.update<n>".
[[nodiscard]] std::string render_group(const CorpusGroup& group, const DriverFactory& factory,
                                       Baseline& baseline, std::vector<std::string>& problems);

} // namespace tessera::layout_parity
