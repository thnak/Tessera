// SPDX-License-Identifier: MIT

// ADR-135: the `FlowFigureBuilder` statements of one `<FlowFigure>`. The figure is data, so this is
// a straight walk of the literal item tree: every prop is read as a literal, string ids are
// resolved to the numeric ids the builder's `add_node` calls return, and nothing here evaluates a
// component expression.

#include "emit_flow_figure_emit.hpp"
#include "emit_flow_figure_values.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

using flow_detail::double_text;
using flow_detail::float_text;
using flow_detail::gradient_stops_text;
using flow_detail::literal_number;
using flow_detail::literal_string;
using flow_detail::prop;
using flow_detail::uint32_text;
using flow_detail::waypoints_text;

struct Emitter {
    CppWriter& writer;
    std::string& error;
    std::map<std::string, std::string> node_vars; // TSX node id -> generated FlowNodeId variable
    int next_node_id = 1;
    // Edge numbering is its own declaration-order sequence from 1, independent of the node ids: a
    // Step `via` names an edge, and the builder assigns edge ids in add_edge call order, not from
    // the nodes an edge joins.
    std::map<std::string, std::string> edge_vars; // TSX edge id -> generated FlowEdgeId variable
    int next_edge_id = 1;

    bool fail(std::string message) {
        return flow_detail::fail(error, std::move(message));
    }

    std::string where(const ir::Node& item, std::string_view prop_name = {}) const {
        std::string text = "`<" + item.element + ">` item `" + item.id + "`";
        if (!prop_name.empty()) {
            text += " prop `" + std::string(prop_name) + "`";
        }
        return text;
    }

    bool number(const ir::Node& item, std::string_view name, bool required,
                std::optional<double>& out) {
        out.reset();
        const ir::Expr* value = prop(item, name);
        if (value == nullptr) {
            if (required) {
                return fail(where(item, name) + " is missing");
            }
            return true;
        }
        const std::optional<double> parsed = literal_number(value);
        if (!parsed) {
            return fail(where(item, name) + " is not a number literal");
        }
        out = parsed;
        return true;
    }

    bool string(const ir::Node& item, std::string_view name, bool required,
                std::optional<std::string>& out) {
        out.reset();
        const ir::Expr* value = prop(item, name);
        if (value == nullptr) {
            if (required) {
                return fail(where(item, name) + " is missing");
            }
            return true;
        }
        const std::optional<std::string> parsed = literal_string(value);
        if (!parsed) {
            return fail(where(item, name) + " is not a string literal");
        }
        out = parsed;
        return true;
    }

    std::optional<std::string> resolve(const std::string& name) const {
        const auto found = node_vars.find(name);
        if (found == node_vars.end()) {
            return std::nullopt;
        }
        return found->second;
    }

    bool emit_root(const ir::Node& root) {
        std::optional<double> width;
        std::optional<double> height;
        std::optional<double> duration;
        std::optional<double> hold;
        if (!number(root, "width", false, width) || !number(root, "height", false, height) ||
            !number(root, "duration", false, duration) || !number(root, "hold", false, hold)) {
            return false;
        }
        if (width && height) {
            std::string width_text;
            std::string height_text;
            if (!uint32_text(*width, width_text) || !uint32_text(*height, height_text)) {
                return fail("a `<FlowFigure>` size is not a non-negative whole number of pixels");
            }
            writer.line("builder.set_size(tessera::rendering::rhi::Extent2D{" + width_text + ", " +
                        height_text + "});");
        }
        if (duration) {
            std::string text;
            if (!double_text(*duration, text)) {
                return fail("a `<FlowFigure>` duration is not a finite number");
            }
            writer.line("builder.set_duration(" + text + ");");
        }
        if (hold) {
            std::string text;
            if (!double_text(*hold, text)) {
                return fail("a `<FlowFigure>` hold is not a finite number");
            }
            writer.line("builder.set_hold(" + text + ");");
        }
        return true;
    }

    bool emit_nodes(const ir::Node& root) {
        for (const ir::Node& item : root.children) {
            if (item.element != "Node") {
                continue;
            }
            std::optional<std::string> tsx_id;
            std::optional<double> x;
            std::optional<double> y;
            std::optional<double> width;
            std::optional<double> height;
            std::optional<std::string> label;
            std::optional<std::string> image;
            std::optional<std::string> vector;
            std::optional<std::string> pattern;
            std::optional<double> pattern_size;
            std::optional<std::string> gradient;
            std::optional<std::string> stops;
            std::optional<double> angle;
            std::optional<double> cx;
            std::optional<double> cy;
            std::optional<double> rx;
            std::optional<double> ry;
            if (!string(item, "id", true, tsx_id) || !number(item, "x", true, x) ||
                !number(item, "y", true, y) || !number(item, "width", true, width) ||
                !number(item, "height", true, height) || !string(item, "label", false, label) ||
                !string(item, "image", false, image) || !string(item, "vector", false, vector) ||
                !string(item, "pattern", false, pattern) ||
                !number(item, "patternSize", false, pattern_size) ||
                !string(item, "gradient", false, gradient) ||
                !string(item, "stops", false, stops) || !number(item, "angle", false, angle) ||
                !number(item, "cx", false, cx) || !number(item, "cy", false, cy) ||
                !number(item, "rx", false, rx) || !number(item, "ry", false, ry)) {
                return false;
            }
            if (node_vars.contains(*tsx_id)) {
                return fail("two FlowNode items share the id `" + *tsx_id +
                            "`; the string id must be unique");
            }
            const std::optional<std::string> rect = flow_detail::rect_text(*x, *y, *width, *height);
            if (!rect) {
                return fail(where(item, "x") + " has a non-finite box");
            }
            const std::string id = std::to_string(next_node_id);
            const std::string var = "flow_node_" + id;
            node_vars.emplace(*tsx_id, var);
            std::string gradient_fill;
            if (gradient || stops || angle || cx || cy || rx || ry) {
                const std::optional<std::string> built = flow_detail::gradient_fill_text(
                    error, where(item), gradient, stops, angle, cx, cy, rx, ry);
                if (!built) {
                    return false;
                }
                gradient_fill = *built;
            }
            std::string spec =
                "tessera::ui::figure::FlowNodeSpec{.id = " + id + "U, .box = " + *rect;
            if (label) {
                spec += ", .label = " + literal_text(ir::LiteralValue{*label});
            }
            if (image) {
                spec += ", .image_asset = " + literal_text(ir::LiteralValue{*image});
            }
            if (vector) {
                spec += ", .vector_asset = " + literal_text(ir::LiteralValue{*vector});
            }
            if (pattern) {
                spec += ", .pattern_asset = " + literal_text(ir::LiteralValue{*pattern});
            }
            if (pattern_size) {
                std::string size_text;
                if (!float_text(*pattern_size, size_text)) {
                    return fail(where(item, "patternSize") + " has a non-finite value");
                }
                spec += ", .pattern_size = " + size_text;
            }
            if (!gradient_fill.empty()) {
                spec += ", .gradient_fill = " + gradient_fill;
            }
            spec += "}";
            writer.line("[[maybe_unused]] const tessera::ui::figure::FlowNodeId " + var +
                        " = builder.add_node(" + spec + ");");
            ++next_node_id;
        }
        return true;
    }

    static std::string route_text(const std::string& route) {
        const char* name = route == "straight" ? "Straight"
                           : route == "curved" ? "Curved"
                           : route == "smooth" ? "Smooth"
                                               : "Orthogonal";
        return "tessera::ui::figure::FlowRouteKind::" + std::string(name);
    }

    bool emit_edges(const ir::Node& root) {
        for (const ir::Node& item : root.children) {
            if (item.element != "Edge") {
                continue;
            }
            std::optional<std::string> from;
            std::optional<std::string> to;
            std::optional<std::string> route;
            std::optional<double> dash_on;
            std::optional<double> dash_off;
            std::optional<std::string> waypoints;
            std::optional<std::string> edge_id;
            if (!string(item, "from", true, from) || !string(item, "to", true, to) ||
                !string(item, "route", false, route) || !string(item, "id", false, edge_id) ||
                !number(item, "dashOn", false, dash_on) ||
                !number(item, "dashOff", false, dash_off) ||
                !string(item, "waypoints", false, waypoints)) {
                return false;
            }
            const std::optional<std::string> from_var = resolve(*from);
            if (!from_var) {
                return fail(where(item, "from") + " names an unknown FlowNode id `" + *from + "`");
            }
            const std::optional<std::string> to_var = resolve(*to);
            if (!to_var) {
                return fail(where(item, "to") + " names an unknown FlowNode id `" + *to + "`");
            }
            if (edge_id && edge_vars.contains(*edge_id)) {
                return fail("two FlowEdge items share the id `" + *edge_id +
                            "`; the string id must be unique");
            }
            std::string spec =
                "tessera::ui::figure::FlowEdgeSpec{.from = " + *from_var + ", .to = " + *to_var;
            if (route) {
                spec += ", .route = " + route_text(*route);
            }
            if (!flow_detail::append_dash_fields(spec, error, where(item), dash_on, dash_off)) {
                return false;
            }
            if (waypoints) {
                const std::optional<std::string> points = waypoints_text(*waypoints);
                if (!points) {
                    return fail(where(item, "waypoints") + " is not a valid point list");
                }
                spec += ", .waypoints = " + *points;
            }
            spec += "}";
            // The returned id is always captured: a later Step may name this edge through `via`,
            // and codegen cannot know the edge id without storing what add_edge returns.
            const std::string var = "flow_edge_" + std::to_string(next_edge_id);
            writer.line("[[maybe_unused]] const tessera::ui::figure::FlowEdgeId " + var +
                        " = builder.add_edge(" + spec + ");");
            if (edge_id) {
                edge_vars.emplace(*edge_id, var);
            }
            ++next_edge_id;
        }
        return true;
    }

    static bool window_text(double begin, double end, std::string& out) {
        std::string begin_text;
        std::string end_text;
        if (!double_text(begin, begin_text) || !double_text(end, end_text)) {
            return false;
        }
        out = "tessera::ui::animation::TimeRange{" + begin_text + ", " + end_text + "}";
        return true;
    }

    bool step_text(const ir::Node& step, std::string& out) {
        std::optional<std::string> at;
        std::optional<double> hold;
        std::optional<double> travel;
        std::optional<std::string> via;
        if (!string(step, "at", true, at) || !number(step, "hold", false, hold) ||
            !number(step, "travel", false, travel) || !string(step, "via", false, via)) {
            return false;
        }
        const std::optional<std::string> at_var = resolve(*at);
        if (!at_var) {
            return fail(where(step, "at") + " names an unknown FlowNode id `" + *at + "`");
        }
        std::optional<std::string> via_var;
        if (via) {
            const auto found = edge_vars.find(*via);
            if (found == edge_vars.end()) {
                return fail(where(step, "via") + " names an unknown FlowEdge id `" + *via + "`");
            }
            via_var = found->second;
        }
        std::string spec = "tessera::ui::figure::FlowStepSpec{.at = " + *at_var;
        std::string text;
        if (hold) {
            if (!double_text(*hold, text)) {
                return fail(where(step, "hold") + " is not a finite number");
            }
            spec += ", .hold = " + text;
        }
        if (travel) {
            if (!double_text(*travel, text)) {
                return fail(where(step, "travel") + " is not a finite number");
            }
            spec += ", .travel = " + text;
        }
        if (via_var) {
            spec += ", .via = " + *via_var;
        }
        spec += "}";
        out = std::move(spec);
        return true;
    }

    bool emit_tasks(const ir::Node& root) {
        for (const ir::Node& item : root.children) {
            if (item.element != "Task") {
                continue;
            }
            std::optional<std::string> label;
            std::optional<double> start;
            if (!string(item, "label", false, label) || !number(item, "start", false, start)) {
                return false;
            }
            std::string steps;
            for (const ir::Node& child : item.children) {
                if (child.element != "Step") {
                    continue;
                }
                std::string step;
                if (!step_text(child, step)) {
                    return false;
                }
                if (!steps.empty()) {
                    steps += ", ";
                }
                steps += step;
            }
            std::string spec = "tessera::ui::figure::FlowTaskSpec{";
            bool first = true;
            if (label) {
                spec += ".label = " + literal_text(ir::LiteralValue{*label});
                first = false;
            }
            if (!first) {
                spec += ", ";
            }
            spec += ".steps = {" + steps + "}";
            if (start) {
                std::string text;
                if (!double_text(*start, text)) {
                    return fail(where(item, "start") + " is not a finite number");
                }
                spec += ", .start = " + text;
            }
            spec += "}";
            writer.line("builder.add_task(" + spec + ");");
        }
        return true;
    }

    static std::string placement_text(const std::string& placement) {
        std::string name = "Above";
        if (placement == "below") {
            name = "Below";
        } else if (placement == "left") {
            name = "Left";
        } else if (placement == "right") {
            name = "Right";
        }
        return "tessera::ui::figure::FlowCuePlacement::" + name;
    }

    bool emit_cues(const ir::Node& root) {
        for (const ir::Node& item : root.children) {
            if (item.element != "Cue") {
                continue;
            }
            std::optional<std::string> target;
            std::optional<std::string> text;
            std::optional<double> begin;
            std::optional<double> end;
            std::optional<std::string> placement;
            if (!string(item, "target", false, target) || !string(item, "text", false, text) ||
                !number(item, "begin", false, begin) || !number(item, "end", false, end) ||
                !string(item, "placement", false, placement)) {
                return false;
            }
            std::string spec = "tessera::ui::figure::FlowCueSpec{";
            bool first = true;
            if (target) {
                const std::optional<std::string> target_var = resolve(*target);
                if (!target_var) {
                    return fail(where(item, "target") + " names an unknown FlowNode id `" +
                                *target + "`");
                }
                spec += ".target = " + *target_var;
                first = false;
            }
            if (placement) {
                if (!first) {
                    spec += ", ";
                }
                spec += ".placement = " + placement_text(*placement);
                first = false;
            }
            if (begin || end) {
                if (!first) {
                    spec += ", ";
                }
                std::string window;
                if (!window_text(begin.value_or(0.0), end.value_or(0.0), window)) {
                    return fail(where(item, "begin") + " has a non-finite window");
                }
                spec += ".window = " + window;
                first = false;
            }
            if (text) {
                if (!first) {
                    spec += ", ";
                }
                spec += ".text = " + literal_text(ir::LiteralValue{*text});
            }
            spec += "}";
            writer.line("builder.add_cue(" + spec + ");");
        }
        return true;
    }

    bool emit_emphasis(const ir::Node& root) {
        for (const ir::Node& item : root.children) {
            if (item.element != "Emphasis") {
                continue;
            }
            std::optional<std::string> target;
            std::optional<std::string> kind;
            std::optional<double> begin;
            std::optional<double> end;
            if (!string(item, "target", true, target) || !string(item, "kind", false, kind) ||
                !number(item, "begin", false, begin) || !number(item, "end", false, end)) {
                return false;
            }
            const std::optional<std::string> target_var = resolve(*target);
            if (!target_var) {
                return fail(where(item, "target") + " names an unknown FlowNode id `" + *target +
                            "`");
            }
            std::string spec = "tessera::ui::figure::FlowEmphasisSpec{.target = " + *target_var;
            if (kind) {
                spec += ", .kind = tessera::ui::figure::FlowEmphasisKind::" +
                        std::string(*kind == "highlight" ? "Highlight" : "Ring");
            }
            if (begin || end) {
                std::string window;
                if (!window_text(begin.value_or(0.0), end.value_or(0.0), window)) {
                    return fail(where(item, "begin") + " has a non-finite window");
                }
                spec += ", .window = " + window;
            }
            spec += "}";
            writer.line("builder.add_emphasis(" + spec + ");");
        }
        return true;
    }
};

} // namespace

bool emit_flow_figure_body(CppWriter& writer, const ir::Node& root, std::string& error) {
    Emitter emitter{writer, error, {}, 1, {}, 1};
    return emitter.emit_root(root) && emitter.emit_nodes(root) && emitter.emit_edges(root) &&
           emitter.emit_tasks(root) && emitter.emit_cues(root) && emitter.emit_emphasis(root);
}

} // namespace tessera::compiler::codegen::internal
