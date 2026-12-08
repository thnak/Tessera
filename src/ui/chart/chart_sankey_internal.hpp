// SPDX-License-Identifier: MIT
//
// Working state shared by the Sankey layout passes (chart_sankey.cpp, chart_sankey_place.cpp).

#pragma once

#include "tessera/ui/chart/chart_sankey.hpp"

#include <cstddef>
#include <vector>

namespace tessera::ui::chart::sankey_detail {

struct Edge {
    std::size_t input_index = 0;
    std::size_t source = 0;
    std::size_t target = 0;
    double value = 0.0;
    bool back = false; // closes a cycle; ignored by layering, ordering and relaxation
};

struct Work {
    std::vector<std::size_t> node_input; // valid node -> index in the input
    std::vector<Edge> edges;
    std::vector<std::vector<std::size_t>> in_edges; // edge indices per node, ascending
    std::vector<std::vector<std::size_t>> out_edges;
    std::vector<double> in_value;
    std::vector<double> out_value;
    std::vector<double> value;
    std::vector<int> layer;
    int layer_count = 0;
    std::vector<std::vector<std::size_t>> columns; // node indices per layer, top to bottom
    std::vector<float> y;
    std::vector<float> h;
    float scale = 0.0f;
};

void build_adjacency(Work& w);
void assign_layers(Work& w, SankeyAlign align);
void order_columns(Work& w, std::uint32_t sweeps);
void place_vertical(Work& w, const SankeyOptions& options);
// Per edge: where its ribbon starts on the source and ends on the target node.
void stack_links(const Work& w, std::vector<float>& source_y, std::vector<float>& target_y);

} // namespace tessera::ui::chart::sankey_detail
