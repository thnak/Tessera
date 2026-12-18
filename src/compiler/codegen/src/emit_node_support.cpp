// SPDX-License-Identifier: MIT

// Helpers of the node emitter, split out of emit_node.cpp (docs/design/compiler.md section 11).

#include "emit_node_groups.hpp"
#include "emit_node_support.hpp"
#include "emit_virtual.hpp"
#include "interpolation.hpp"

#include <charconv>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail_node(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

std::string node_comment(const ir::Node& node) {
    std::string out = "// " + node.id;
    if (!node.events.empty()) {
        out += " events={";
        bool first = true;
        for (const auto& [name, target] : node.events) {
            out += (first ? "" : ",") + name + ":" + target;
            first = false;
        }
        out += "}";
    }
    return out;
}

std::string node_location(const ir::Node& node) {
    return node.source.file + ":" + std::to_string(node.source.line) + ":" +
           std::to_string(node.source.column);
}

// The canonical text of an inline style expression the builder can apply without an expression
// evaluation: a string/int/double literal, or an all-text template folded the way
// `static_text_value` folds text. Nullopt for a value only `apply_state()` can compute (an
// animation, state read, conditional, ...).
std::optional<std::string> static_inline_style_literal(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&expr.literal)) {
            return *text;
        }
        if (const auto* integer = std::get_if<std::int64_t>(&expr.literal)) {
            return std::to_string(*integer);
        }
        if (std::holds_alternative<double>(expr.literal)) {
            return literal_text(expr.literal);
        }
        return std::nullopt;
    }
    if (const std::optional<std::string> folded = static_text_value(&expr); folded) {
        return *folded;
    }
    return std::nullopt;
}

std::optional<std::string_view> literal_string(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

std::optional<std::uint64_t> parse_automation_id(std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

const ListTextSite* find_text_site(const std::vector<ListTextSite>* sites, unsigned ordinal) {
    if (sites == nullptr) {
        return nullptr;
    }
    for (const ListTextSite& site : *sites) {
        if (site.ordinal == ordinal) {
            return &site;
        }
    }
    return nullptr;
}

// `static_cast<tessera::ui::NodeId>(N)` for the static tree; inside a list-item builder the
// template's pre-order id is offset by the item index so every generated node instance has a unique
// NodeId (damage tracking keys previous bounds on it).
std::string node_id_text(const ir::Node& node, NodeEmitState& state, std::string& error) {
    std::string number;
    std::string suffix = "u";
    if (node.ui_id.empty()) {
        // Slice 10 computes uiId; until then the pre-order index is the deterministic placeholder.
        number = std::to_string(state.next_id++);
    } else {
        for (const char c : node.ui_id) {
            if (std::isdigit(static_cast<unsigned char>(c)) == 0) {
                error = "TESSERA_CODEGEN_UNSUPPORTED: node `" + node.id +
                        "` has a non-numeric uiId `" + node.ui_id + "`";
                return {};
            }
        }
        ++state.next_id;
        number = node.ui_id;
        suffix = "ull";
    }
    if (state.index_expr.empty()) {
        return "static_cast<tessera::ui::NodeId>(" + number + suffix + " + node_id_base_)";
    }
    if (!state.inner_slot_expr.empty()) {
        // Issue #1191: a retained inner row's id carries both levels inside the outer item's
        // stride block: the outer slot offsets by one stride, and the inner slot offsets by a
        // wide odd multiple inside it, so neither level can alias the other (the existing
        // one-level scheme already relies on `node_id_base_` for cross-instance uniqueness;
        // this only has to separate the two levels within one owner).
        return "static_cast<tessera::ui::NodeId>(" + number + suffix + " + node_id_base_ + " +
               state.index_expr + " * kItemIdStride + " + state.inner_slot_expr +
               " * kInnerItemIdStride)";
    }
    return "static_cast<tessera::ui::NodeId>(" + number + suffix + " + node_id_base_ + " +
           state.index_expr + " * kItemIdStride)";
}

bool reads_prop(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Ref && expr.id.starts_with("prop::")) {
        return true;
    }
    // ADR-066 item 3: a spread update's base is a ref id, not an operand: `{ ...props.size, w: 1 }`
    // reads the prop, so the state re-seeds from it exactly as a written `props.size` would.
    if (expr.kind == ir::ExprKind::RecordUpdate && expr.id.starts_with("prop::")) {
        return true;
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (operand && reads_prop(*operand)) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr.parts) {
        if (part.expr && reads_prop(*part.expr)) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr.fields) {
        if (field.value && reads_prop(*field.value)) {
            return true;
        }
    }
    return false;
}

std::string state_seeded_name(std::string_view id) {
    return member_name(id) + "seeded_";
}

bool emit_element_kind(NodeEmitContext& context) {
    // A Stage is an ordinary box in the 2D scene (ADR-126); a FlowFigure is too (ADR-135). Their
    // data subtrees live in the generated base, not in scene nodes.
    const std::string kind =
        context.node.kind == ir::NodeKind::Stage || context.node.kind == ir::NodeKind::FlowFigure
            ? std::string("View")
            : std::string(ir::node_kind_name(context.node.kind));
    context.writer.line(context.variable + "->set_element_kind(\"" + kind + "\");");
    if (context.node.kind == ir::NodeKind::CustomElement) {
        if (context.node.element.empty()) {
            return fail_node(context.error, "a CustomElement (`" + context.node.id +
                                                "`) needs its manifest `element` id");
        }
        context.writer.line(context.variable + "->set_custom_element_id(" +
                            literal_text(ir::LiteralValue{context.node.element}) + ");");
        const std::string field =
            context.state.item_out.empty() ? std::string("this->") : context.state.item_out + ".";
        context.writer.line(field + "element_node_" + std::to_string(context.ordinal) +
                            "_ = " + context.variable + ".get();");
    }
    if (context.node.kind != ir::NodeKind::VirtualList &&
        context.node.kind != ir::NodeKind::VirtualGrid) {
        return true;
    }
    if (context.state.plan == nullptr) {
        return fail_node(context.error,
                         "the virtual collection `" + context.node.id +
                             "` requires the dynamic plan; this is an internal codegen error");
    }
    context.virtual_collection = context.state.plan->virtual_collection(context.ordinal);
    if (context.virtual_collection == nullptr) {
        return fail_node(context.error, "the virtual collection `" + context.node.id +
                                            "` is missing from the plan");
    }
    // The item window is attached to this fixed container node by apply_virtual_<n>().
    context.writer.line("this->" + item_table_prefix(*context.virtual_collection) +
                        "_ = " + context.variable + ".get();");
    return true;
}

} // namespace tessera::compiler::codegen::internal
