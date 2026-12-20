// SPDX-License-Identifier: MIT
//
// The seam between the corpus and a layout engine. The harness only ever calls a `Driver`; the
// first factory below wraps the current (Yoga-backed) `LayoutEngine` through its public API. A
// later slice adds a factory for the new engine, and one for a Yoga-direct oracle, and runs the
// same corpus, scripts and baselines against each (ADR-143 section 5, items 1, 3, 4 and 5).

#pragma once

#include "parity_corpus.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <string>

namespace tessera::layout_parity {

struct Driver {
    // From scratch: no state is kept between calls other than the text cache.
    std::function<ui::layout::LayoutResult(const ui::layout::LayoutInput&,
                                           const ui::layout::LayoutViewport&)>
        layout;
    // Incremental: `result` carries state between calls, as the host's retained result does.
    std::function<void(ui::layout::LayoutResult&, const ui::layout::LayoutInput&,
                       const ui::layout::LayoutViewport&)>
        update;
    // One subtree in isolation, rooted at the node with `id`, at (0, 0).
    std::function<ui::layout::LayoutResult(const ui::layout::LayoutInput&, std::uint64_t,
                                           const ui::layout::LayoutViewport&)>
        subtree;
    // The engine's node ledger (ADR-143 section 5 item 6): live and peak live nodes and one
    // node's bytes. Null when the driver has no store to read.
    std::function<ui::layout::LayoutNodeStats()> stats;
};

// Makes a Driver over a fresh engine (empty caches) for the given measurer.
struct DriverFactory {
    std::string name;
    std::function<std::expected<Driver, std::string>(Measurer)> make;
};

// The engine through `LayoutEngine`. `font_path` is the face the `Font` measurer loads.
[[nodiscard]] DriverFactory current_engine_factory(std::string font_path);

} // namespace tessera::layout_parity
