// SPDX-License-Identifier: MIT
//
// The layout parity corpus (ADR-143 section 4 slice 1): deterministic cases that pin what the
// layout engine produces, so a replacement engine can be held to the same boxes. A case is data
// (a layout input tree, a viewport, a measurer); nothing here names an engine.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tessera::layout_parity {

// Which text measurer the case lays out with. `Font` is the FreeType/HarfBuzz measurer over the
// fixture face the harness is given; `Stub` is the fixed-advance one.
enum class Measurer : std::uint8_t { Stub, Font };

struct CorpusCase {
    std::string name;
    Measurer measurer = Measurer::Stub;
    ui::layout::LayoutViewport viewport{400.0f, 300.0f};
    // One frame is a plain layout. Several frames are a retained edit sequence: the harness lays
    // frame 0 out, then feeds each later frame through `layout_update` and requires it to equal a
    // from-scratch layout of the same frame. Ids must be explicit and stable across frames.
    std::vector<ui::layout::LayoutInput> frames;
    // Non-zero: the harness also lays this subtree out in isolation (`layout_subtree`) from frame
    // 0.
    std::uint64_t subtree_id = 0;
};

// A snapshot file's worth of cases (`tests/golden/layout/<file>.txt`).
struct CorpusGroup {
    std::string file;
    std::vector<CorpusCase> cases;
};

[[nodiscard]] CorpusGroup flex_group();
[[nodiscard]] CorpusGroup flex_more_group();
[[nodiscard]] CorpusGroup block_text_group();
[[nodiscard]] CorpusGroup grid_group();
[[nodiscard]] CorpusGroup grid_lanes_group();
[[nodiscard]] CorpusGroup table_group();
[[nodiscard]] CorpusGroup contents_absolute_group();
[[nodiscard]] CorpusGroup retained_group();

// Every group, in snapshot order.
[[nodiscard]] std::vector<CorpusGroup> all_groups();

// Builds a one-frame case; ids are numbered in pre-order.
[[nodiscard]] CorpusCase single(std::string name, float width, float height,
                                ui::layout::LayoutInput root, Measurer measurer = Measurer::Stub);

} // namespace tessera::layout_parity
