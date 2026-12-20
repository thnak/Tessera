// SPDX-License-Identifier: MIT

// ADR-149 Phase 0 emitter: a subtree that is fully static becomes one `constexpr`
// ComponentTemplateNode table plus a single `instantiate_component()` call, instead of one
// `std::make_unique<Node>` and a dozen setters per node. It is a measurement switch
// (`--data-driven-template`, off by default), and Phase 0 measured it as too narrow to move
// compile time: real components put an expression, an aria attribute or a dynamic child on almost
// every node, so the table captures a handful of nodes, while the generated-header cost sits in
// `apply_props`, the child `build` calls and the engine-header floor (ADR-149 Evidence).
//
// Eligibility is deliberately conservative: a subtree is captured only when every row can express
// its node completely and nothing else in the component addresses those nodes (dynamic text and
// metadata, events, refs, conditional branches, list templates, item builders, line mapping). A
// failed check writes nothing and the normal emitter runs, so this path can only ever replace
// statements whose output is equivalent, never silently drop one.

#include "core/data_driven_scope.hpp"
#include "core/emit_common.hpp"
#include "core/painted_text.hpp"
#include "emit_template.hpp"
#include "forms/form_binding.hpp"
#include "plan/emit_aria_constants.hpp"
#include "plan/emit_dynamic.hpp"
#include "plan/emit_dynamic_collect.hpp"
#include "plan/emit_static_names.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// `ComponentTemplateNode::parent` is 16 bits; a table past this could not spell its parent row.
constexpr std::size_t kMaxTemplateRows = 65535;

// One ready-to-write row: every value has already been validated as a constant expression.
struct TemplateRow {
    std::uint16_t parent = 0; // 1-based row index, 0 attaches to the root
    ir::NodeKind kind = ir::NodeKind::View;
    std::string class_expression; // `tessera::ui::style::kClassList<"...">`, empty for none
    std::uint64_t node_id = 0;
    std::uint64_t automation_id = 0;
    std::string role_expression; // `tessera::ui::AriaRole::...`, empty for none
    std::string text;            // a `Text` payload; empty is still an applied empty payload
    bool has_text = false;       // the node paints text (every captured `Text` node does)
};

// The shape checks every row must pass: no dynamic form, no inline style, no event, and no node
// identity the runtime row cannot spell (element id, tag, part, aria-*, focus and index flags).
bool row_shape_is_static(const ir::Node& node) {
    if (!node.condition && !node.loop && !node.presence && node.provider.empty() &&
        !node.provider_value && !node.component_expr && !node.dynamic_expr &&
        node.spread_props.empty() && !node.key && !node.fallback && !node.item_template &&
        node.mount.empty() && !node.lazy && node.name.empty() && node.slot.empty() &&
        !node.slot_index && node.element.empty() && node.component.empty() &&
        node.image_sources.empty() && node.media_sources.empty() && node.events.empty() &&
        node.style.empty()) {
        return true;
    }
    return false;
}

// A numeric node id: the `uiId` when present, else the pre-order ordinal (the fallback
// `node_id_text` uses). Nullopt for a non-numeric or out-of-range `uiId`.
std::optional<std::uint64_t> row_node_id(const ir::Node& node, unsigned ordinal) {
    if (node.ui_id.empty()) {
        return ordinal;
    }
    std::uint64_t value = 0;
    const char* const begin = node.ui_id.data();
    const char* const end = begin + node.ui_id.size();
    const auto [parsed, error] = std::from_chars(begin, end, value);
    if (error != std::errc{} || parsed != end) {
        return std::nullopt;
    }
    return value;
}

// A `Text` row paints exactly the static payload `emit_paint_payload` would; a `View` row paints
// nothing. Rejects a `Text` with children (inline spans) or without a text expression, both of
// which the straight-line emitter treats specially.
bool row_text(const ir::Node& node, TemplateRow& row) {
    if (node.kind == ir::NodeKind::View) {
        return node.text == nullptr;
    }
    if (!node.children.empty()) {
        return false;
    }
    const ir::Expr* expr = painted_text(node);
    if (expr == nullptr) {
        return false;
    }
    const std::optional<std::string> text = static_text_value(expr);
    if (!text) {
        return false;
    }
    row.text = *text;
    row.has_text = true;
    return true;
}

// The row for `node`, or nullopt when the node (not its subtree) is not fully static. `ordinal` is
// the pre-order ordinal the collectors use, which is also the id fallback.
std::optional<TemplateRow> make_row(const ir::Node& node, unsigned ordinal) {
    if (node.kind != ir::NodeKind::View && node.kind != ir::NodeKind::Text) {
        return std::nullopt;
    }
    if (!row_shape_is_static(node)) {
        return std::nullopt;
    }
    const auto node_id = row_node_id(node, ordinal);
    if (!node_id) {
        return std::nullopt;
    }
    TemplateRow row;
    row.kind = node.kind;
    row.node_id = *node_id;
    if (!node.automation_id.empty()) {
        const std::optional<std::uint64_t> automation = parse_automation_id(node.automation_id);
        // 0 is the row's "no automation id"; the generated setter would still write a zero id (and
        // allocate the node's decor slot), so an authored 0 keeps the straight-line path.
        if (!automation || *automation == 0) {
            return std::nullopt;
        }
        row.automation_id = *automation;
    }
    // The only props a row can spell: a constant class list and a canonical role. `id`, `tag`,
    // `part`, `aria-*` and `baselineOffset` have no row field, and every other prop is behaviour.
    const ir::Expr* class_prop = nullptr;
    const ir::Expr* role_prop = nullptr;
    for (const auto& [name, value] : node.props) {
        if (name == "className") {
            class_prop = value.get();
        } else if (name == "role") {
            role_prop = value.get();
        } else {
            return std::nullopt;
        }
    }
    if (class_prop != nullptr) {
        const std::optional<std::string_view> text = literal_string(class_prop);
        if (!text || !static_class_text(*text)) {
            return std::nullopt;
        }
        row.class_expression = static_class_expr(*text);
    }
    if (role_prop != nullptr) {
        const std::optional<std::string_view> text = literal_string(role_prop);
        if (!text) {
            return std::nullopt;
        }
        row.role_expression = aria_role_expression(*text);
        if (row.role_expression.empty()) {
            return std::nullopt;
        }
    }
    if (!row_text(node, row)) {
        return std::nullopt;
    }
    return row;
}

// The component-level collectors that address a node by ordinal, or a ref by node id. Any hit
// means generated code outside the table keeps a pointer or a member for that node, so the
// subtree cannot be captured.
bool referenced_elsewhere(const NodeEmitState& state, const std::vector<const ir::Node*>& nodes,
                          unsigned start) {
    if (nodes.size() >= kMaxTemplateRows) {
        return true;
    }
    const unsigned end = start + static_cast<unsigned>(nodes.size());
    const auto in_range = [start, end](unsigned ordinal) {
        return ordinal >= start && ordinal < end;
    };
    for (const EventAdapter& adapter : state.adapters) {
        if (in_range(adapter.ordinal)) {
            return true;
        }
    }
    for (const DynamicText& text : state.dynamic_text) {
        if (in_range(text.ordinal)) {
            return true;
        }
    }
    for (const DynamicMetadata& metadata : state.dynamic_metadata) {
        if (in_range(metadata.ordinal)) {
            return true;
        }
    }
    for (const ControlledInput& input : state.controlled_inputs) {
        if (in_range(input.ordinal)) {
            return true;
        }
    }
    for (const ir::Ref& ref : state.component.refs) {
        for (const ir::Node* node : nodes) {
            if (ref.target == node->id) {
                return true;
            }
        }
    }
    if (state.forms != nullptr) {
        for (unsigned ordinal = start; ordinal < end; ++ordinal) {
            if (state.forms->form(ordinal) != nullptr || state.forms->field(ordinal) != nullptr) {
                return true;
            }
        }
    }
    if (state.plan != nullptr) {
        for (unsigned ordinal = start; ordinal < end; ++ordinal) {
            if (state.plan->group(ordinal) != nullptr || state.plan->list(ordinal) != nullptr ||
                state.plan->virtual_collection(ordinal) != nullptr) {
                return true;
            }
        }
    }
    return false;
}

// Walks `node`'s subtree in pre-order, appending rows and nodes. Returns false as soon as any node
// or edge is not fully static; nothing outside `rows`/`nodes` is touched.
bool collect_subtree(const ir::Node& node, unsigned ordinal, std::uint16_t parent_row,
                     std::vector<TemplateRow>& rows, std::vector<const ir::Node*>& nodes) {
    if (rows.size() >= kMaxTemplateRows) {
        return false;
    }
    const std::optional<TemplateRow> row = make_row(node, ordinal);
    if (!row) {
        return false;
    }
    const auto row_index = static_cast<std::uint16_t>(rows.size() + 1); // 1-based
    TemplateRow value = *row;
    value.parent = parent_row;
    rows.push_back(std::move(value));
    nodes.push_back(&node);
    for (const ir::Node& child : node.children) {
        // Every captured node is one pre-order ordinal, so the next child's ordinal is the start
        // plus the nodes collected so far.
        const unsigned child_ordinal = ordinal + static_cast<unsigned>(nodes.size());
        if (!collect_subtree(child, child_ordinal, row_index, rows, nodes)) {
            return false;
        }
    }
    return true;
}

std::string kind_expression(ir::NodeKind kind) {
    return kind == ir::NodeKind::Text ? "tessera::ui::ElementKind::Text"
                                      : "tessera::ui::ElementKind::View";
}

std::string row_initializer(const TemplateRow& row) {
    std::string line = "{.parent = " + std::to_string(row.parent) + "u";
    line += ", .element = " + kind_expression(row.kind);
    if (!row.class_expression.empty()) {
        line += ", .class_list = " + row.class_expression;
    }
    line += ", .node_id = " + std::to_string(row.node_id) + "ull";
    if (row.automation_id != 0) {
        line += ", .automation_id = " + std::to_string(row.automation_id) + "ull";
    }
    if (!row.role_expression.empty()) {
        line += ", .role = " + row.role_expression + ", .has_role = true";
    }
    if (row.has_text) {
        line += ", .text = " + literal_text(ir::LiteralValue{row.text});
    }
    return line + "},";
}

bool builder_mode(const NodeEmitState& state) {
    // Inside a list-item builder the node ids carry the item offset and the item record owns the
    // pointers; the static tree of build() is the only place a table is valid today.
    return state.locals != nullptr || state.text_sites != nullptr ||
           state.metadata_sites != nullptr || !state.index_expr.empty() ||
           !state.inner_slot_expr.empty() || !state.text_out.empty() ||
           !state.metadata_out.empty() || !state.item_out.empty() || state.markers != nullptr;
}

} // namespace

bool emit_data_driven_subtree(CppWriter& writer, const ir::Node& node, NodeEmitState& state,
                              const std::string& parent_expr, std::string& error) {
    if (!data_driven_template_enabled() || builder_mode(state)) {
        return false;
    }
    std::vector<TemplateRow> rows;
    std::vector<const ir::Node*> nodes;
    rows.reserve(16);
    nodes.reserve(16);
    const unsigned start = state.next_id;
    if (!collect_subtree(node, start, 0, rows, nodes)) {
        return false;
    }
    if (referenced_elsewhere(state, nodes, start)) {
        return false;
    }
    if (start + rows.size() > 0xFFFFFFFFu) {
        error = "TESSERA_CODEGEN_UNSUPPORTED: the static subtree `" + node.id +
                "` overflows the generated node ordinal space";
        return false;
    }
    const std::string stem = std::to_string(start);
    const std::string table = "tessera_template_" + stem;
    const std::string count = std::to_string(rows.size());
    writer.line("// " + node.id + " (ADR-149: " + count +
                " static nodes as one component template table)");
    writer.line("static constexpr std::array<tessera::ui::ComponentTemplateNode, " + count + "> " +
                table + " = {{");
    ++writer.indent;
    for (const TemplateRow& row : rows) {
        writer.line(row_initializer(row));
    }
    --writer.indent;
    writer.line("}};");
    // A nested row attaches to an earlier row through the array the runtime fills; a flat table
    // (every row a direct child) needs no pointer output at all.
    const bool nested =
        rows.size() > 1 && std::any_of(rows.begin(), rows.end(),
                                       [](const TemplateRow& row) { return row.parent != 0; });
    if (nested) {
        const std::string created = "tessera_nodes_" + stem;
        writer.line("std::array<tessera::ui::Node*, " + count + "> " + created + "{};");
        writer.line("tessera::ui::instantiate_component(" + table + ", *" + parent_expr +
                    ", node_id_base_, " + created + ".data());");
    } else {
        writer.line("tessera::ui::instantiate_component(" + table + ", *" + parent_expr +
                    ", node_id_base_);");
    }
    state.next_id += static_cast<unsigned>(rows.size());
    state.next_var += static_cast<unsigned>(rows.size());
    return true;
}

} // namespace tessera::compiler::codegen::internal
