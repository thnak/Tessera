// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/animation/motion_path.hpp"
#include "tessera/ui/animation/timeline.hpp"
#include "tessera/ui/figure/flow_figure_spec.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace tessera::ui::figure {

struct FlowFigureBuildOptions {
    const text::TextMeasurer* measurer = nullptr; // null = deterministic StubTextMeasurer
    bool measure_text = true;
    double min_travel_seconds = 0.15;
};

enum class FlowFigureErrorCode : std::uint8_t {
    None,
    EmptyFigure,
    DuplicateFlowNodeId,
    DuplicateEdgeId,
    UnknownFlowNode,
    UnknownFlowEdge,
    InvalidBox,
    InvalidTiming,
    NonFiniteValue,
    AmbiguousRoute,
    NoRouteBetweenSteps,
    NoRouteGeometry,
};

struct FlowFigureError {
    FlowFigureErrorCode code = FlowFigureErrorCode::None;
    std::uint32_t ref = 0; // node/edge/task id where meaningful
    std::string_view message;
};

// One wrapped line of a CompiledLabel (ADR-135 slice 23): the line's own text slice (a word
// cannot be split, so an overlong word keeps its full width and overflows like CSS overflow
// visible) and its figure-local rect. Lines exist only when wrapping produced more than one;
// a single-line label keeps the historical one-run path (empty lines).
struct CompiledLabelLine {
    std::string text;
    rendering::rhi::Rect rect{};
};

struct CompiledLabel {
    std::string text;
    rendering::rhi::Rect rect{}; // figure-local, resolved at build time (whole label)
    float font_size = 0.0F;
    rendering::rhi::Color color{};
    std::vector<CompiledLabelLine> lines;
};

struct CompiledEdge {
    FlowEdgeSpec spec;
    animation::MotionPath path;
    // Build-time flattened copy so paint never allocates a prefix polyline.
    std::vector<std::vector<rendering::path::PointF>> flat;
    std::vector<float> flat_end; // cumulative length at each sub-path end
    float length = 0.0F;
    animation::TrackId reveal = animation::kNoTrack;
    double reveal_begin = 0.0;
    double reveal_end = 0.0;
};

struct CompiledTaskLeg {
    std::size_t edge = 0; // stable index into CompiledFlowFigure::edges
    animation::TrackId progress = animation::kNoTrack;
    double depart = 0.0;
    double arrive = 0.0;
};

struct CompiledTask {
    FlowTaskSpec spec;
    std::vector<CompiledTaskLeg> legs;
    double begin = 0.0;
    double finish = 0.0;
};

struct CompiledCue {
    FlowCueSpec spec;
    rendering::rhi::Rect bubble{}; // figure-local, resolved and clamped at build
    CompiledLabel text;
};

struct CompiledFlowFigure {
    FlowFigureTheme theme{};
    rendering::rhi::Extent2D size{};
    animation::Timeline timeline;
    std::vector<FlowNodeSpec> nodes;
    std::vector<CompiledLabel> node_labels; // parallel to nodes; empty text draws nothing
    std::vector<CompiledEdge> edges;
    std::vector<CompiledTask> tasks;
    // Parallel to tasks; only text/font_size/color and the measured size in `rect` are
    // meaningful (the position rides beside the moving dot, resolved by the painter).
    std::vector<CompiledLabel> task_labels;
    std::vector<CompiledCue> cues;
    std::vector<FlowEmphasisSpec> emphasis;
    double content_end = 0.0;
};

// Stateful convenience builder. IDs of 0 are assigned sequentially; codegen can emit these
// calls and store returned ids without inventing its own numbering.
class FlowFigureBuilder {
public:
    explicit FlowFigureBuilder(FlowFigureTheme theme = {});

    FlowNodeId add_node(FlowNodeSpec node);
    FlowEdgeId add_edge(FlowEdgeSpec edge);
    FlowTaskId add_task(FlowTaskSpec task);
    FlowCueId add_cue(FlowCueSpec cue);
    void add_emphasis(FlowEmphasisSpec emphasis);

    void set_size(rendering::rhi::Extent2D size);
    void set_duration(double seconds); // 0 = derive
    void set_hold(double seconds);

    [[nodiscard]] std::expected<CompiledFlowFigure, FlowFigureError>
    build(const FlowFigureBuildOptions& options = {}) const;

private:
    FlowFigureSpec spec_;
    FlowNodeId next_node_ = 1;
    FlowEdgeId next_edge_ = 1;
    FlowTaskId next_task_ = 1;
    FlowCueId next_cue_ = 1;
};

// Compiles declarative data into tracks, motion paths, flattened route prefixes and measured
// labels. Validation failures are values, never exceptions or partial figures.
[[nodiscard]] std::expected<CompiledFlowFigure, FlowFigureError>
build_flow_figure(FlowFigureSpec spec, const FlowFigureBuildOptions& options = {});

} // namespace tessera::ui::figure
