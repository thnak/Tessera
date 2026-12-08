// SPDX-License-Identifier: MIT
//
// SankeyChart layout unit (docs/design/chart-companion-types.md section 5). Pure geometry: nodes
// {id, label, color} and links {source, target, value} in, node rectangles and link ribbon anchors
// out. No rendering, no text, no clock; the same input and options give bit-identical output.
//
// Layout: layer assignment by longest path (then the alignment option), node height proportional to
// the larger of its in and out value, a bounded number of barycentric ordering sweeps to reduce
// crossings, vertical placement by bounded iterative relaxation with collision resolution, and
// link stacking at each node ordered by the other end's position. Bad input never throws: it is
// dropped and reported as a diagnostic (a cycle's back edges are dropped, or kept as loops).

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

inline constexpr std::string_view kChartSankeyCycle = "TESSERA_CHART_SANKEY_CYCLE";
inline constexpr std::string_view kChartSankeyValue = "TESSERA_CHART_SANKEY_VALUE";
inline constexpr std::string_view kChartSankeyUnknownNode = "TESSERA_CHART_SANKEY_UNKNOWN_NODE";
inline constexpr std::string_view kChartSankeySelfLink = "TESSERA_CHART_SANKEY_SELF_LINK";
inline constexpr std::string_view kChartSankeyDuplicateId = "TESSERA_CHART_SANKEY_DUPLICATE_ID";

struct SankeyDiagnostic {
    std::string_view code; // one of the constants above
    std::string path;      // for example "links[3].value" or "nodes[2].id"
    std::string message;   // one sentence for the developer
};

struct SankeyNode {
    std::string id;
    std::string label;
    path::Rgba8 color{110, 120, 140, 255};
};

struct SankeyLink {
    std::string source; // node id
    std::string target; // node id
    double value = 0.0; // finite and >= 0
};

struct SankeyData {
    std::vector<SankeyNode> nodes;
    std::vector<SankeyLink> links;
};

enum class SankeyAlign : std::uint8_t {
    Left,    // by longest path from the sources
    Right,   // by longest path to the sinks, so sinks sit in the last column
    Center,  // Left, with source nodes moved next to their nearest target
    Justify, // Left, with sink nodes moved to the last column
};

inline constexpr std::uint32_t kMaxSankeyRelaxIterations = 64;
inline constexpr std::uint32_t kMaxSankeyOrderSweeps = 32;

struct SankeyOptions {
    float width = 0.0f; // layout area in pixels; a non-positive side gives zero-size nodes
    float height = 0.0f;
    float node_width = 16.0f;
    float node_padding = 8.0f; // vertical gap between nodes of one column
    SankeyAlign align = SankeyAlign::Justify;
    std::uint32_t order_sweeps = 4; // barycentric passes (each is one forward and one backward)
    std::uint32_t relax_iterations =
        8; // relaxation rounds (each is one right-to-left, one left-to-right)
    bool loop_back_edges =
        false; // keep a cycle's back edges as loop ribbons instead of dropping them
};

struct SankeyNodeLayout {
    std::size_t input_index = 0; // index in SankeyData::nodes
    std::string id;
    std::string label;
    path::Rgba8 color;
    int layer = 0;
    double value = 0.0; // max(in_value, out_value)
    double in_value = 0.0;
    double out_value = 0.0;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

struct SankeyLinkLayout {
    std::size_t input_index = 0; // index in SankeyData::links
    std::size_t source = 0;      // index in SankeyLayout::nodes
    std::size_t target = 0;
    double value = 0.0;
    float width = 0.0f;    // value * SankeyLayout::scale
    float source_y = 0.0f; // top of the ribbon where it leaves the source node
    float target_y = 0.0f; // top of the ribbon where it enters the target node
    bool loop = false;     // a back edge kept by SankeyOptions::loop_back_edges
};

struct SankeyLayout {
    std::vector<SankeyNodeLayout> nodes; // valid nodes in input order
    std::vector<SankeyLinkLayout> links; // kept links in input order
    int layer_count = 0;
    float scale = 0.0f; // pixels per unit of value, shared by every node and link
    std::vector<SankeyDiagnostic> diagnostics;
};

[[nodiscard]] SankeyLayout layout_sankey(const SankeyData& data, const SankeyOptions& options);

} // namespace tessera::ui::chart
