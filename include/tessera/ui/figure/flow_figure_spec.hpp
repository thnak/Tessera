// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/timeline.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::figure {

namespace rhi = rendering::rhi;
namespace anim = animation;

// Declarative flow-figure authoring (ADR-135 sample slice). A figure is data: boxes, edges,
// travelling tasks made of steps, timed cues, and emphasis windows. The builder compiles that
// data to Timeline tracks + MotionPaths, so neither a hand-written render loop nor a JS engine
// is needed to animate it. Names avoid the existing tessera-ui `Timeline` widget and generic
// `Task`/`Cue` collisions.

using FlowNodeId = std::uint32_t;
inline constexpr FlowNodeId kNoFlowNode = 0;
using FlowEdgeId = std::uint32_t;
inline constexpr FlowEdgeId kNoFlowEdge = 0;
using FlowTaskId = std::uint32_t;
inline constexpr FlowTaskId kNoFlowTask = 0;
using FlowCueId = std::uint32_t;
inline constexpr FlowCueId kNoFlowCue = 0;

enum class FlowRouteKind : std::uint8_t {
    Straight,
    Orthogonal,
    // One cubic bezier between the same dominant-axis portals the orthogonal route bends at:
    // control points leave the source portal along its exit direction and enter the target
    // portal along its entry direction, each offset by half the portal distance (the usual
    // elbow-curve shape). Explicit waypoints still win and stay a polyline.
    Curved,
    // Catmull-Rom spline through explicit waypoints (>= 3), flattened by MotionPath at build
    // time. With fewer than three waypoints it is the plain waypoint polyline; with none the
    // builder falls back to the orthogonal portal route, so `Smooth` alone never invents a
    // curve between portals (that is what `Curved` already does).
    Smooth
};
enum class FlowLabelAlign : std::uint8_t { Start, Center, End };
enum class FlowCuePlacement : std::uint8_t { Above, Below, Left, Right };
enum class FlowEmphasisKind : std::uint8_t { Highlight, Ring };

struct FlowFigureTheme {
    rhi::Color node_fill{0.12F, 0.16F, 0.22F, 1.0F};
    rhi::Color node_border{0.30F, 0.38F, 0.48F, 1.0F};
    rhi::Color node_text{0.90F, 0.93F, 0.97F, 1.0F};
    rhi::Color edge_track{0.22F, 0.27F, 0.34F, 1.0F};
    rhi::Color edge_active{0.22F, 0.74F, 0.97F, 1.0F};
    rhi::Color task{1.0F, 1.0F, 1.0F, 1.0F};
    rhi::Color cue_fill{0.10F, 0.14F, 0.20F, 0.96F};
    rhi::Color cue_text{0.90F, 0.93F, 0.97F, 1.0F};
    rhi::Color highlight{0.98F, 0.80F, 0.08F, 1.0F};
    float node_radius = 8.0F;
    float node_border_width = 1.0F;
    float edge_width = 2.0F;
    float task_radius = 5.0F;
    float emphasis_width = 2.0F;
    float font_size = 14.0F;
    float task_speed = 120.0F;    // path units/s used when a step omits explicit travel
    double reveal_stagger = 0.12; // seconds between auto-derived edge reveals
    double reveal_min_seconds = 0.25;
};

enum class FlowGradientShape : std::uint8_t { Linear, Radial };

struct FlowGradientStop {
    float offset = 0.0F; // 0..1 along the gradient line/ramp
    rhi::Color color{};
};

// Optional gradient fill for a node, painted instead of the solid fill. Stops are authored in
// declaration order and handed to the sink as-is (the sink owns ramp sampling); more than
// kMaxDrawStops (32) stops keeps the first 32. Radial centre/radii are fractions of the node
// box, so a figure rescales without recomputing geometry.
struct FlowGradientFill {
    FlowGradientShape shape = FlowGradientShape::Linear;
    float angle_degrees = 180.0F; // CSS gradient line direction (linear only)
    float center_x = 0.5F;        // radial centre, fraction of box width
    float center_y = 0.5F;        // radial centre, fraction of box height
    float radius_x = 0.5F;        // radial radius, fraction of box width
    float radius_y = 0.5F;        // radial radius, fraction of box height
    std::vector<FlowGradientStop> stops{};
};

struct FlowNodeSpec {
    FlowNodeId id = kNoFlowNode; // 0 = builder assigns
    rhi::Rect box{};             // figure-local pixels; width/height must be positive
    std::string label{}; // = {} keeps designated initializers warning-free under -Werror // single
                         // line; empty draws no label
    FlowLabelAlign label_align = FlowLabelAlign::Center;
    std::optional<float> corner_radius{};
    std::optional<rhi::Color> fill{};
    std::optional<rhi::Color> border{};
    std::optional<rhi::Color> label_color{};
    // Embedded-asset names painted into the node box (after the fill, under the border and label).
    // Empty draws nothing, exactly like an empty label; the sink resolves and fits the asset.
    std::string image_asset{};                       // raster image (draw_image)
    std::string vector_asset{};                      // vector asset (draw_vector)
    std::optional<FlowGradientFill> gradient_fill{}; // replaces the solid fill when set
    // Pattern fill (ADR-135 slice 17): an image tiled over the node box in square cells of
    // `pattern_size` figure-local pixels (edge cells are clipped samples of the asset through
    // the draw's uv, not stretched). Painted over the fill/gradient and under the media above.
    // Empty asset or a non-positive size draws nothing; the tile count grows with box area over
    // cell area, so the author owns that cost. Appended at the tail so aggregate initializations
    // written against the older field order keep their meaning: new payload fields go last.
    std::string pattern_asset{};
    float pattern_size = 0.0F;
};

struct FlowEdgeSpec {
    FlowEdgeId id = kNoFlowEdge; // 0 = builder assigns
    FlowNodeId from = kNoFlowNode;
    FlowNodeId to = kNoFlowNode;
    FlowRouteKind route = FlowRouteKind::Orthogonal;
    // Explicit figure-local waypoints. When empty the builder routes between node sides.
    std::vector<rendering::path::PointF> waypoints{};
    std::optional<rhi::Color> color{};
    float width = 0.0F; // 0 = theme edge width
    // Empty (begin == end) derives a reveal window from task legs or declaration order.
    anim::TimeRange reveal{};
    anim::Easing reveal_easing{};
    // True dashed strokes (ADR-135 slice 18): on/off run lengths in figure-local pixels,
    // applied by the painter's segment stamps (both track and revealed prefix share the phase,
    // measured from the route start). Solid unless BOTH are positive; a zero in either keeps
    // the historical continuous stroke. No sink dash primitive is involved. Tail-appended like
    // the node pattern fields so older aggregate initializations keep their meaning.
    float dash_on = 0.0F;
    float dash_off = 0.0F;
};

struct FlowStepSpec {
    FlowNodeId at = kNoFlowNode;
    double hold = 0.0;   // dwell at `at` before departing to the next step
    double travel = 0.0; // seconds to the next step; 0 derives from edge length / task speed
    FlowEdgeId via = kNoFlowEdge; // 0 = the unique edge between this and the next node
    anim::Easing travel_easing{};
};

struct FlowTaskSpec {
    FlowTaskId id = kNoFlowTask; // 0 = builder assigns
    std::string label{};
    std::vector<FlowStepSpec> steps{}; // >= 1; >= 2 to travel
    double start = 0.0;                // time at the first step, including its hold
    std::optional<rhi::Color> color{};
    float radius = 0.0F; // 0 = theme task radius
};

struct FlowCueSpec {
    FlowCueId id = kNoFlowCue;       // 0 = builder assigns
    FlowNodeId target = kNoFlowNode; // 0 = free `position` is used
    rendering::path::PointF position{};
    FlowCuePlacement placement = FlowCuePlacement::Above;
    anim::TimeRange window{}; // half-open [begin, end]
    double fade_in = 0.15;
    double fade_out = 0.15;
    std::string text{}; // single line; empty draws only the bubble
};

struct FlowEmphasisSpec {
    FlowNodeId target = kNoFlowNode;
    FlowEmphasisKind kind = FlowEmphasisKind::Ring;
    anim::TimeRange window{};
    anim::Easing easing{};
    std::optional<rhi::Color> color{};
    float width = 0.0F; // 0 = theme emphasis width
};

struct FlowFigureSpec {
    rhi::Extent2D size{};  // intrinsic authored extent in pixels
    double duration = 0.0; // 0 = derive; shorter than content is raised to content end + hold
    double hold = 0.0;     // trailing hold after content ends
    FlowFigureTheme theme{};
    std::vector<FlowNodeSpec> nodes;
    std::vector<FlowEdgeSpec> edges;
    std::vector<FlowTaskSpec> tasks;
    std::vector<FlowCueSpec> cues;
    std::vector<FlowEmphasisSpec> emphasis;
};

} // namespace tessera::ui::figure
