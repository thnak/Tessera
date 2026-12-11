// SPDX-License-Identifier: MIT
//
// Shared support of the FlowFigure paint tests (ADR-135): the recording sink, small geometry
// helpers, the four-box fixture the golden test pins, and one-shot seek+paint. Split out of
// flow_figure_paint_tests.cpp so each file stays under the size limit.

#pragma once

#include "tessera/ui/animation/timeline.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_painter.hpp"
#include "tessera/ui/figure/flow_figure_spec.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace flow_paint_test {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::animation::Timeline;
using tessera::ui::figure::CompiledFlowFigure;
using tessera::ui::figure::FlowCueId;
using tessera::ui::figure::FlowCueSpec;
using tessera::ui::figure::FlowEdgeId;
using tessera::ui::figure::FlowEdgeSpec;
using tessera::ui::figure::FlowEmphasisKind;
using tessera::ui::figure::FlowEmphasisSpec;
using tessera::ui::figure::FlowFigureBuilder;
using tessera::ui::figure::FlowFigureError;
using tessera::ui::figure::FlowFigurePaintOptions;
using tessera::ui::figure::FlowGradientFill;
using tessera::ui::figure::FlowGradientShape;
using tessera::ui::figure::FlowGradientStop;
using tessera::ui::figure::FlowLabelAlign;
using tessera::ui::figure::FlowNodeId;
using tessera::ui::figure::FlowNodeSpec;
using tessera::ui::figure::FlowRouteKind;
using tessera::ui::figure::FlowStepSpec;
using tessera::ui::figure::FlowTaskId;
using tessera::ui::figure::FlowTaskSpec;
using tessera::ui::figure::paint_flow_figure;
using tessera::ui::paint::TextDraw;

inline constexpr std::uint32_t kWidth = 370;
inline constexpr std::uint32_t kHeight = 160;
inline constexpr double kHold = 0.5;
inline constexpr std::size_t kNpos = static_cast<std::size_t>(-1);

bool near(double lhs, double rhs, double tolerance = 1e-5) {
    return std::abs(lhs - rhs) <= tolerance;
}

bool near(float lhs, float rhs, float tolerance = 1e-5F) {
    return std::abs(lhs - rhs) <= tolerance;
}

bool same_color(const Color& lhs, const Color& rhs, float tolerance = 1e-5F) {
    return near(lhs.r, rhs.r, tolerance) && near(lhs.g, rhs.g, tolerance) &&
           near(lhs.b, rhs.b, tolerance) && near(lhs.a, rhs.a, tolerance);
}

bool intersects(const Rect& lhs, const Rect& rhs) {
    return lhs.x < rhs.right() && rhs.x < lhs.right() && lhs.y < rhs.bottom() &&
           rhs.y < lhs.bottom();
}

enum class Kind : std::uint8_t {
    FillRect,
    FillRoundedRect,
    FillRoundedRing,
    Text,
    Image,
    Vector,
    LinearGradient,
    RadialGradient
};

// Every paint command the figure emits, flattened in call order.
class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    struct Event {
        Kind kind = Kind::FillRect;
        Rect rect;
        Color color;
        std::string text;
        // The explicit uv of an Image event (slice 17 pattern tiles); full-range when unset.
        Rect uv{0.0F, 0.0F, 1.0F, 1.0F};
    };

    void fill_rect(const Rect& rect, const Color& color) override {
        events.push_back({Kind::FillRect, rect, color, {}});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float /*radius*/) override {
        events.push_back({Kind::FillRoundedRect, rect, color, {}});
    }
    void fill_rounded_ring(const Rect& rect, const Color& color, float /*radius*/,
                           float /*width*/) override {
        events.push_back({Kind::FillRoundedRing, rect, color, {}});
    }
    void draw_text(const TextDraw& run) override {
        events.push_back({Kind::Text, run.rect, run.color, std::string(run.text)});
    }
    void draw_image(const tessera::ui::paint::ImageDraw& draw) override {
        RecordingSink::Event event{Kind::Image, draw.rect, draw.tint, std::string(draw.asset)};
        if (draw.uv) {
            event.uv = *draw.uv;
        }
        events.push_back(std::move(event));
    }
    void fill_linear_gradient(const tessera::ui::paint::GradientDraw& draw) override {
        for (std::size_t i = 0; i < draw.stop_count; ++i) {
            events.push_back({Kind::LinearGradient, draw.rect, draw.stops[i].color,
                              std::to_string(draw.stops[i].offset)});
        }
        if (draw.stop_count == 0) {
            events.push_back({Kind::LinearGradient, draw.rect, {}, {}});
        }
    }
    void fill_radial_gradient(const tessera::ui::paint::RadialGradientDraw& draw) override {
        for (std::size_t i = 0; i < draw.stop_count; ++i) {
            events.push_back({Kind::RadialGradient, draw.rect, draw.stops[i].color,
                              std::to_string(draw.stops[i].offset)});
        }
        if (draw.stop_count == 0) {
            events.push_back({Kind::RadialGradient, draw.rect, {}, {}});
        }
    }
    void draw_vector(const tessera::ui::paint::VectorDraw& draw) override {
        events.push_back({Kind::Vector, draw.rect, draw.tint, std::string(draw.asset)});
    }

    [[nodiscard]] std::size_t count(Kind kind, const Color& color) const {
        std::size_t total = 0;
        for (const Event& event : events) {
            if (event.kind == kind && same_color(event.color, color)) {
                ++total;
            }
        }
        return total;
    }

    [[nodiscard]] std::size_t count_color(const Color& color) const {
        std::size_t total = 0;
        for (const Event& event : events) {
            if (same_color(event.color, color)) {
                ++total;
            }
        }
        return total;
    }

    [[nodiscard]] std::size_t first(Kind kind, const Color& color) const {
        for (std::size_t i = 0; i < events.size(); ++i) {
            if (events[i].kind == kind && same_color(events[i].color, color)) {
                return i;
            }
        }
        return kNpos;
    }

    [[nodiscard]] std::size_t first_kind(Kind kind) const {
        for (std::size_t i = 0; i < events.size(); ++i) {
            if (events[i].kind == kind) {
                return i;
            }
        }
        return kNpos;
    }

    [[nodiscard]] std::size_t last(Kind kind, const Color& color) const {
        for (std::size_t i = events.size(); i > 0; --i) {
            if (events[i - 1].kind == kind && same_color(events[i - 1].color, color)) {
                return i - 1;
            }
        }
        return kNpos;
    }

    [[nodiscard]] bool has_text(std::string_view text) const {
        for (const Event& event : events) {
            if (event.kind == Kind::Text && event.text == text) {
                return true;
            }
        }
        return false;
    }

    std::vector<Event> events;
};

// The same four-box fixture the golden test pins.
std::expected<CompiledFlowFigure, FlowFigureError> make_figure() {
    FlowFigureBuilder builder;
    builder.set_size({kWidth, kHeight});
    builder.set_hold(kHold);

    const FlowNodeId n1 = builder.add_node(FlowNodeSpec{.box = {10.0F, 63.0F, 70.0F, 34.0F},
                                                        .label = "Feed",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});
    const FlowNodeId n2 = builder.add_node(FlowNodeSpec{.box = {150.0F, 13.0F, 70.0F, 34.0F},
                                                        .label = "Hop",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});
    const FlowNodeId n3 = builder.add_node(FlowNodeSpec{.box = {150.0F, 113.0F, 70.0F, 34.0F},
                                                        .label = "Check",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});
    const FlowNodeId n4 = builder.add_node(FlowNodeSpec{.box = {290.0F, 63.0F, 70.0F, 34.0F},
                                                        .label = "Done",
                                                        .corner_radius = {},
                                                        .fill = {},
                                                        .border = {},
                                                        .label_color = {}});

    builder.add_edge(FlowEdgeSpec{.from = n1,
                                  .to = n2,
                                  .route = FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {},
                                  .reveal_easing = {}});
    builder.add_edge(FlowEdgeSpec{.from = n2,
                                  .to = n3,
                                  .route = FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {},
                                  .reveal_easing = {}});
    builder.add_edge(FlowEdgeSpec{.from = n3,
                                  .to = n4,
                                  .route = FlowRouteKind::Orthogonal,
                                  .waypoints = {},
                                  .color = {},
                                  .width = 0.0F,
                                  .reveal = {},
                                  .reveal_easing = {}});

    builder.add_task(FlowTaskSpec{
        .label = "A",
        .steps =
            {FlowStepSpec{.at = n1, .hold = 0.2, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n2, .hold = 0.3, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n3, .hold = 0.2, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n4, .hold = 0.4, .travel = 0.0, .via = {}, .travel_easing = {}}},
        .start = 0.0,
        .color = {},
        .radius = 0.0F});
    builder.add_task(FlowTaskSpec{
        .label = "B",
        .steps =
            {FlowStepSpec{.at = n1, .hold = 0.1, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n2, .hold = 0.2, .travel = 0.0, .via = {}, .travel_easing = {}},
             FlowStepSpec{.at = n3, .hold = 0.3, .travel = 0.0, .via = {}, .travel_easing = {}}},
        .start = 1.2,
        .color = {},
        .radius = 0.0F});

    builder.add_cue(FlowCueSpec{.target = n2,
                                .placement = tessera::ui::figure::FlowCuePlacement::Above,
                                .window = {0.8, 2.0},
                                .fade_in = 0.15,
                                .fade_out = 0.15,
                                .text = "Routing"});
    builder.add_emphasis(FlowEmphasisSpec{.target = n4,
                                          .kind = FlowEmphasisKind::Ring,
                                          .window = {2.6, 3.4},
                                          .easing = {},
                                          .color = {},
                                          .width = 0.0F});
    builder.add_emphasis(FlowEmphasisSpec{.target = n2,
                                          .kind = FlowEmphasisKind::Highlight,
                                          .window = {0.4, 1.2},
                                          .easing = {},
                                          .color = {},
                                          .width = 0.0F});
    return builder.build();
}

Timeline seeked(const CompiledFlowFigure& figure, double t) {
    Timeline timeline = figure.timeline;
    timeline.seek(t);
    return timeline;
}

RecordingSink paint_at(const CompiledFlowFigure& figure, double t, float opacity = 1.0F,
                       FlowFigurePaintOptions options = {}) {
    const Timeline timeline = seeked(figure, t);
    RecordingSink sink;
    paint_flow_figure(figure, timeline,
                      {0.0F, 0.0F, static_cast<float>(kWidth), static_cast<float>(kHeight)},
                      opacity, sink, options);
    return sink;
}

} // namespace flow_paint_test
