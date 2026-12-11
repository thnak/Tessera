// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/figure/flow_figure.hpp"

#include <cstddef>
#include <unordered_map>

namespace tessera::ui::figure {

// Measures node labels and cue bubbles once at build time (flow_figure_build.cpp calls this so
// paint never measures or allocates). `node_index` maps authored node ids to positions in
// `out.nodes`; all cue targets were validated by the caller.
void measure_labels_and_cues(CompiledFlowFigure& out, const FlowFigureSpec& spec,
                             const std::unordered_map<FlowNodeId, std::size_t>& node_index,
                             const FlowFigureBuildOptions& options);

} // namespace tessera::ui::figure
