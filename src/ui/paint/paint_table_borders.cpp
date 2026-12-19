// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_table_borders.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::ui::paint::detail {
namespace {

constexpr float kEpsilon = 0.01f;

struct Segment {
    rhi::Rect rect;
    rhi::Color color;
    float width = 0.0f;
    int style_rank = 0;
    // CSS 17.6.2.1 source order: 0 a cell, 1 a row, 2 a row group, 3 a column, 4 a column group,
    // 5 the table.
    int origin = 0;
    std::size_t order = 0;
    bool horizontal = false;
    bool hidden = false; // `border-style: hidden`: wins every conflict and paints nothing
};

// CSS 17.6.2.1 style order, highest first: double, solid, dashed, dotted, ridge, outset, groove,
// inset.
int style_rank(const style::ComputedStyle& style, const char* property) {
    const auto id = style::property_id(property);
    const auto value =
        id == style::PropertyId::Count ? style::StyleValue{} : style.keyword_or_raw(id);
    constexpr std::array<std::string_view, 8> kOrder = {"inset",  "groove", "outset", "ridge",
                                                        "dotted", "dashed", "solid",  "double"};
    if (value == nullptr) {
        return 0;
    }
    for (std::size_t i = 0; i < kOrder.size(); ++i) {
        if (*value == kOrder[i]) {
            return static_cast<int>(i) + 1;
        }
    }
    return 0;
}

// True when `lhs` wins a conflict with `rhs`.
bool beats(const Segment& lhs, const Segment& rhs) {
    if (lhs.hidden != rhs.hidden) {
        return lhs.hidden;
    }
    if (lhs.width != rhs.width) {
        return lhs.width > rhs.width;
    }
    if (lhs.style_rank != rhs.style_rank) {
        return lhs.style_rank > rhs.style_rank;
    }
    if (lhs.origin != rhs.origin) {
        return lhs.origin < rhs.origin;
    }
    return lhs.order < rhs.order;
}

bool contains(const rhi::Rect& outer, const rhi::Rect& inner) {
    return inner.x >= outer.x - kEpsilon && inner.y >= outer.y - kEpsilon &&
           inner.x + inner.width <= outer.x + outer.width + kEpsilon &&
           inner.y + inner.height <= outer.y + outer.height + kEpsilon;
}

// Whether `high` hides `low`. A hidden border has no width of its own, so it covers whatever it
// spans along the line, which is the whole boundary it sits on.
bool covers(const Segment& high, const Segment& low) {
    if (high.hidden) {
        const rhi::Rect& a = high.rect;
        const rhi::Rect& b = low.rect;
        return high.horizontal
                   ? b.x >= a.x - kEpsilon && b.x + b.width <= a.x + a.width + kEpsilon
                   : b.y >= a.y - kEpsilon && b.y + b.height <= a.y + a.height + kEpsilon;
    }
    return contains(high.rect, low.rect);
}

// The four edge strips of one box. A vertical strip runs the full height of the box, so where a
// wider vertical border meets a narrower horizontal one the corner belongs to the wider (the strips
// are painted weakest first). A `hidden` edge has no width, only a position on the boundary.
void add_box(std::vector<Segment>& out, const style::ComputedStyle& style, const rhi::Rect& box,
             float device_scale, int origin) {
    const BorderWidths widths = snap_border_widths(border_widths(style, box), device_scale);
    const std::array<std::optional<rhi::Color>, 4> colors =
        border_colors(style, current_color(style));
    struct Edge {
        rhi::Rect rect;
        float width;
        const char* style_property;
        bool horizontal;
    };
    const std::array<Edge, 4> edges = {{
        {{box.x, box.y, box.width, widths.top}, widths.top, "border-top-style", true},
        {{box.x + box.width - widths.right, box.y, widths.right, box.height},
         widths.right,
         "border-right-style",
         false},
        {{box.x, box.y + box.height - widths.bottom, box.width, widths.bottom},
         widths.bottom,
         "border-bottom-style",
         true},
        {{box.x, box.y, widths.left, box.height}, widths.left, "border-left-style", false},
    }};
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const auto declared = style.keyword_or_raw(style::property_id(edges[i].style_property));
        const bool hidden = declared != nullptr && style::keyword_equals(*declared, "hidden");
        if (!hidden && (edges[i].width <= 0.0f || !colors[i] || colors[i]->a <= 0.0f ||
                        edges[i].rect.height <= 0.0f || edges[i].rect.width <= 0.0f)) {
            continue;
        }
        Segment segment;
        segment.rect = edges[i].rect;
        segment.hidden = hidden;
        if (!hidden) {
            segment.color = *colors[i];
        }
        segment.width = edges[i].width;
        segment.style_rank = style_rank(style, edges[i].style_property);
        segment.origin = origin;
        segment.order = out.size();
        segment.horizontal = edges[i].horizontal;
        out.push_back(segment);
    }
}

bool is_part(const style::ComputedStyle& style, std::string_view display) {
    const auto value = style.keyword_or_raw(style::PropertyId::Display);
    return value != nullptr && *value == display;
}

// Collects the cells below a row or group, in tree order, with their boxes in the table's frame.
void collect_cells(const Node& parent, StyleProvider& styles, float x, float y,
                   const rhi::Rect& table, float device_scale, std::vector<Segment>& out) {
    for (const auto& child : parent.live_children()) {
        if (!child->rendered()) {
            continue;
        }
        const rhi::Rect bounds = child->bounds();
        const float child_x = x + bounds.x;
        const float child_y = y + bounds.y;
        const style::ComputedStyle& style = styles.resolve(*child); // read before the next resolve
        const rhi::Rect box{table.x + child_x, table.y + child_y, bounds.width, bounds.height};
        if (is_part(style, "table-cell")) {
            add_box(out, style, box, device_scale, 0);
        } else if (is_part(style, "table-row")) {
            add_box(out, style, box, device_scale, 1);
            collect_cells(*child, styles, child_x, child_y, table, device_scale, out);
        } else if (is_part(style, "table-column")) {
            add_box(out, style, box, device_scale, 3);
        } else if (is_part(style, "table-column-group")) {
            add_box(out, style, box, device_scale, 4);
            collect_cells(*child, styles, child_x, child_y, table, device_scale, out);
        } else if (is_part(style, "table-row-group") || is_part(style, "table-header-group") ||
                   is_part(style, "table-footer-group")) {
            add_box(out, style, box, device_scale, 2);
            collect_cells(*child, styles, child_x, child_y, table, device_scale, out);
        }
    }
}

// Whether a segment of `all` (sorted by position across the line) is covered by a winner.
std::vector<bool> dominated(const std::vector<Segment>& all,
                            const std::vector<std::size_t>& group) {
    std::vector<std::size_t> sorted = group;
    const auto position = [&all](std::size_t index) {
        const Segment& segment = all[index];
        return segment.horizontal ? segment.rect.y : segment.rect.x;
    };
    std::sort(sorted.begin(), sorted.end(),
              [&](std::size_t lhs, std::size_t rhs) { return position(lhs) < position(rhs); });
    float reach = 0.0f;
    for (const std::size_t index : sorted) {
        reach = std::max(reach, all[index].width);
    }
    std::vector<bool> covered(all.size(), false);
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        const Segment& low = all[sorted[i]];
        for (std::size_t j = i + 1; j < sorted.size(); ++j) {
            const Segment& high = all[sorted[j]];
            if (position(sorted[j]) - position(sorted[i]) > reach) {
                break;
            }
            if (beats(high, low) && covers(high, low)) {
                covered[sorted[i]] = true;
            } else if (beats(low, high) && covers(low, high)) {
                covered[sorted[j]] = true;
            }
        }
    }
    return covered;
}

} // namespace

bool is_collapsed_table(const style::ComputedStyle& style) {
    if (!parsed_paint_style(style).border_collapse) {
        return false;
    }
    const auto collapse = style.keyword_or_raw(style::PropertyId::BorderCollapse);
    return collapse != nullptr && style::keyword_equals(*collapse, "collapse") &&
           (is_part(style, "table") || is_part(style, "inline-table"));
}

bool collapses_borders(const style::ComputedStyle& style) {
    if (!parsed_paint_style(style).border_collapse) {
        return false;
    }
    const auto collapse = style.keyword_or_raw(style::PropertyId::BorderCollapse);
    return is_collapsed_table(style) ||
           (collapse != nullptr && style::keyword_equals(*collapse, "collapse") &&
            (is_part(style, "table-cell") || is_part(style, "table-row") ||
             is_part(style, "table-column") || is_part(style, "table-column-group") ||
             is_part(style, "table-row-group") || is_part(style, "table-header-group") ||
             is_part(style, "table-footer-group")));
}

void paint_collapsed_table_borders(const Node& node, const style::ComputedStyle& table_style,
                                   StyleProvider& styles, const rhi::Rect& rect, float opacity,
                                   float device_scale, PaintSink& sink, PaintStats& stats) {
    std::vector<Segment> segments;
    add_box(segments, table_style, rect, device_scale, 5);
    collect_cells(node, styles, 0.0f, 0.0f, rect, device_scale, segments);
    if (segments.empty()) {
        return;
    }
    std::vector<std::size_t> horizontal;
    std::vector<std::size_t> vertical;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        (segments[i].horizontal ? horizontal : vertical).push_back(i);
    }
    const std::vector<bool> lost_horizontal = dominated(segments, horizontal);
    const std::vector<bool> lost_vertical = dominated(segments, vertical);
    std::vector<std::size_t> winners;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        if (!(lost_horizontal[i] || lost_vertical[i])) {
            winners.push_back(i);
        }
    }
    // Weakest first, so where two borders only partly overlap the stronger one is on top.
    std::sort(winners.begin(), winners.end(), [&](std::size_t lhs, std::size_t rhs) {
        return beats(segments[rhs], segments[lhs]);
    });
    for (const std::size_t index : winners) {
        rhi::Color color = segments[index].color;
        color.a *= opacity;
        if (!segments[index].hidden && color.a > 0.0f) {
            sink.fill_rect(segments[index].rect, color);
            ++stats.borders;
        }
    }
}

} // namespace tessera::ui::paint::detail
