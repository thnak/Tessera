// SPDX-License-Identifier: MIT

// What one scene node *is* (docs/design/compiler.md section 11): the rejection of the node kinds
// codegen cannot emit, the `std::make_unique<Node>` creation, and the element kind, id, className,
// automationId, role, `part`, aria-* and inline-style attributes. The behavioural groups (events,
// refs, focus, scroll, paint) live in emit_node_behavior.cpp; the order both files run in is the
// call list in emit_node.cpp.

#include "emit_canvas.hpp"
#include "emit_image.hpp"
#include "emit_node_groups.hpp"
#include "emit_node_support.hpp"
#include "emit_static_names.hpp"
#include "emit_vector.hpp"
#include "emit_virtual.hpp"
#include "interpolation.hpp"
#include "tessera/compiler/ir/stage_props.hpp"
#include "value_ops.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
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

} // namespace

const ir::Expr* NodeEmitContext::prop(std::string_view name) const {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

bool NodeEmitContext::is_dynamic_metadata(MetadataField field, std::string_view name) const {
    return std::any_of(state.dynamic_metadata.begin(), state.dynamic_metadata.end(),
                       [&](const DynamicMetadata& entry) {
                           return entry.ordinal == ordinal && entry.field == field &&
                                  entry.name == name;
                       });
}

bool NodeEmitContext::has_item_metadata() const {
    if (state.metadata_sites == nullptr) {
        return false;
    }
    return std::any_of(state.metadata_sites->begin(), state.metadata_sites->end(),
                       [&](const ListMetadataSite& site) { return site.ordinal == ordinal; });
}

NodeEmitContext::Outcome emit_node_prelude(NodeEmitContext& context) {
    const ir::Node& node = context.node;
    NodeEmitState& state = context.state;
    switch (node.kind) {
    case ir::NodeKind::VirtualList:
    case ir::NodeKind::VirtualGrid:
        // The collection is a plain fixed container; its item window is attached by
        // apply_virtual_<n>() and its item template is never built here.
        if (state.locals != nullptr) {
            fail(context.error, "a virtual collection (`" + node.id +
                                    "`) inside a list template is deferred; wrap it in an element");
            return NodeEmitContext::Outcome::Failed;
        }
        break;
    case ir::NodeKind::Component:
        // A component instance owns its own state and is never inlined; its host node and the
        // caller's slot content are emitted by the composition path. Inside a list template the
        // instance is one record of the item (docs/design/compiler-node-state.md section 3).
        return emit_component_node(context.writer, node, state, context.variable, context.error)
                   ? NodeEmitContext::Outcome::Emitted
                   : NodeEmitContext::Outcome::Failed;
    case ir::NodeKind::Slot:
        fail(context.error,
             "a Slot (`" + node.id + "`) is a child position, not a node the build() tree creates");
        return NodeEmitContext::Outcome::Failed;
    default:
        break;
    }
    if (state.plan == nullptr && (node.condition || node.loop)) {
        fail(context.error, "a dynamic child (`" + node.id +
                                "`) requires the dynamic plan; this is an internal codegen error");
        return NodeEmitContext::Outcome::Failed;
    }
    // Inside a list-item builder the template root keeps its `loop`; outside one, a loop node is a
    // template that build() never emits (the plan's group walk handles it).
    const bool item_builder = state.text_sites != nullptr;
    if (node.loop && !item_builder) {
        fail(context.error, "a loop template (`" + node.id +
                                "`) must be a child of a container; the component root cannot be a "
                                "template");
        return NodeEmitContext::Outcome::Failed;
    }
    // Every expression recorded in this node must have a C++ spelling even though the scene API
    // cannot apply it yet: an unsupported expression is rejected here, never silently dropped.
    for (const auto& [name, value] : node.props) {
        if (node.kind == ir::NodeKind::CustomElement) {
            continue; // manifest-typed props are emitted by the generated prop-bag builder
        }
        // Element metadata is emitted by the static/dynamic metadata paths below, which support
        // text interpolation; the generic expression validation only covers other props.
        if (name == "id" || name == "className" || name == "role" || name == "focusGroup" ||
            name.rfind("aria-", 0) == 0) {
            continue;
        }
        // ADR-126: the catalog props of a Stage are emitted into its element tree, not read here.
        if (node.kind == ir::NodeKind::Stage && ir::is_stage_root_prop(name)) {
            continue;
        }
        // The `Path` vector payload owns these props (emit_vector.cpp) and rejects a non-literal
        // value with a diagnostic that names the prop; validating them here would report the
        // generic expression error first.
        // A `Button`'s `label` is its caption: painted_text() hands it to the text passes, which
        // check it is printable (and interpolate it) exactly as for a `Text`.
        if (node.kind == ir::NodeKind::Button && name == "label") {
            continue;
        }
        if (node.kind == ir::NodeKind::Path &&
            (name == "d" || name == "viewBox" || name == "fill" || name == "stroke" ||
             name == "strokeWidth" || name == "strokeLinecap" || name == "strokeLinejoin" ||
             name == "fillRule" || name == "label")) {
            continue;
        }
        // `Canvas.label` is its accessible name (emit_canvas.cpp), with the same non-literal
        // rejection as `Path.label` - not the generic expression error (P18).
        if (node.kind == ir::NodeKind::Canvas && name == "label") {
            continue;
        }
        if (value) {
            const ExprEmission emission = emit_expr(*value, state.component);
            if (!emission.error.empty()) {
                fail(context.error, "prop `" + name + "`: " + emission.error);
                return NodeEmitContext::Outcome::Failed;
            }
        }
    }
    if (node.style.size() > 16) {
        fail(context.error, "node `" + node.id + "` has more than 16 inline style declarations");
        return NodeEmitContext::Outcome::Failed;
    }
    // The module's record type table, so a style value that reads a record member resolves to the
    // member's declared type (#827). Empty when the state carries no module, which keeps the old
    // behaviour for a caller that never set one.
    const std::span<const ir::RecordType> module_records =
        state.module != nullptr ? std::span<const ir::RecordType>(state.module->types)
                                : std::span<const ir::RecordType>{};
    // Inside an item builder a style value may read the loop item/index (a per-item inline style,
    // issue #1240), so the loop locals are in scope for the type check.
    const LocalBindings no_locals;
    const LocalBindings& type_locals = state.locals != nullptr ? *state.locals : no_locals;
    for (const auto& [name, value] : node.style) {
        if (value &&
            !printable_text_expression(*value, state.component, module_records, type_locals)) {
            fail(context.error, "style `" + name + "` has no printable C++ type");
            return NodeEmitContext::Outcome::Failed;
        }
    }
    // A dynamic style declaration's property name is resolved now, not at run time: an unknown
    // property is a generation-time error with the node's source location (ADR-085 slice 6).
    if (const InlineStyleResolver* resolver = active_inline_style_resolver();
        resolver != nullptr && resolver->resolve_property != nullptr) {
        for (const auto& [name, value] : node.style) {
            if (!value || static_inline_style_literal(*value)) {
                continue;
            }
            std::string property_id;
            std::string resolver_error;
            if (resolver->resolve_property(resolver->context, name, property_id, resolver_error) ==
                InlineStyleResolution::Error) {
                fail(context.error,
                     "inline style property `" + name + "` on node `" + node.id + "` (" +
                         node_location(node) +
                         "): " + (resolver_error.empty() ? "unknown property" : resolver_error));
                return NodeEmitContext::Outcome::Failed;
            }
        }
    }
    if (node.key && !item_builder) {
        // A key inside a list template reads loop locals and is emitted by apply_list_<n>(); the
        // node builder never sees it.
        const ExprEmission emission = emit_expr(*node.key, state.component);
        if (!emission.error.empty()) {
            fail(context.error, "key: " + emission.error);
            return NodeEmitContext::Outcome::Failed;
        }
    }
    context.item_builder = item_builder;
    return NodeEmitContext::Outcome::Proceed;
}

bool emit_node_creation(NodeEmitContext& context) {
    context.id = node_id_text(context.node, context.state, context.error);
    if (!context.error.empty()) {
        return false;
    }
    context.writer.line(node_comment(context.node));
    context.ordinal = context.state.next_var;
    context.text_site = find_text_site(context.state.text_sites, context.ordinal);
    context.dynamic =
        context.text_site != nullptr ||
        std::any_of(context.state.dynamic_text.begin(), context.state.dynamic_text.end(),
                    [&](const DynamicText& entry) { return entry.ordinal == context.ordinal; });
    context.variable = "node_" + std::to_string(context.state.next_var++);
    context.writer.line("auto " + context.variable + " = std::make_unique<tessera::ui::Node>(" +
                        context.id + ");");
    return true;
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
            return fail(context.error, "a CustomElement (`" + context.node.id +
                                           "`) needs its manifest `element` id");
        }
        context.writer.line(context.variable + "->set_custom_element_id(" +
                            literal_text(ir::LiteralValue{context.node.element}) + ");");
        context.writer.line("this->element_node_" + std::to_string(context.ordinal) +
                            "_ = " + context.variable + ".get();");
    }
    if (context.node.kind != ir::NodeKind::VirtualList &&
        context.node.kind != ir::NodeKind::VirtualGrid) {
        return true;
    }
    if (context.state.plan == nullptr) {
        return fail(context.error,
                    "the virtual collection `" + context.node.id +
                        "` requires the dynamic plan; this is an internal codegen error");
    }
    context.virtual_collection = context.state.plan->virtual_collection(context.ordinal);
    if (context.virtual_collection == nullptr) {
        return fail(context.error,
                    "the virtual collection `" + context.node.id + "` is missing from the plan");
    }
    // The item window is attached to this fixed container node by apply_virtual_<n>().
    context.writer.line("this->" + item_table_prefix(*context.virtual_collection) +
                        "_ = " + context.variable + ".get();");
    return true;
}

void emit_dynamic_metadata_pointers(NodeEmitContext& context) {
    for (const DynamicMetadata& entry : context.state.dynamic_metadata) {
        if (entry.ordinal == context.ordinal) {
            context.writer.line(metadata_member(entry) + "_node_ = " + context.variable +
                                ".get();");
        }
    }
}

void emit_item_metadata_pointers(NodeEmitContext& context) {
    if (context.state.metadata_sites == nullptr) {
        return;
    }
    for (const ListMetadataSite& site : *context.state.metadata_sites) {
        if (site.ordinal == context.ordinal) {
            context.writer.line(context.state.metadata_out + "[" + std::to_string(site.site) +
                                "] = " + context.variable + ".get();");
        }
    }
}

bool emit_element_metadata(NodeEmitContext& context) {
    if (const ir::Expr* id_prop = context.prop("id")) {
        const std::optional<std::string_view> text = literal_string(id_prop);
        if (text && static_id_text(*text)) {
            // ADR-120: a literal id is a build-time symbol, installed with the component's names.
            context.writer.line(context.variable + "->set_element_id(" + static_symbol_expr(*text) +
                                ");");
        } else if (text) {
            context.writer.line(context.variable + "->set_element_id(" +
                                literal_text(ir::LiteralValue{std::string(*text)}) + ");");
        } else if (!context.is_dynamic_metadata(MetadataField::ElementId, "id") &&
                   !context.has_item_metadata()) {
            return fail(context.error, "id: a dynamic element id has no printable type");
        }
    }
    if (const ir::Expr* class_prop = context.prop("className")) {
        const std::optional<std::string_view> text = literal_string(class_prop);
        if (text && static_class_text(*text)) {
            context.writer.line(context.variable + "->set_class_name(" + static_class_expr(*text) +
                                ");");
        } else if (text) {
            context.writer.line(context.variable + "->set_class_name(" +
                                literal_text(ir::LiteralValue{std::string(*text)}) + ");");
        } else if (!context.is_dynamic_metadata(MetadataField::ClassName, "className") &&
                   !context.has_item_metadata()) {
            return fail(context.error, "className: a dynamic class has no printable type");
        }
    }
    if (!context.node.automation_id.empty()) {
        const std::optional<std::uint64_t> value = parse_automation_id(context.node.automation_id);
        if (!value) {
            return fail(context.error, "node `" + context.node.id +
                                           "` has a non-numeric automationId `" +
                                           context.node.automation_id + "`");
        }
        context.writer.line(context.variable + "->set_automation_id(" + std::to_string(*value) +
                            "ull);");
    }
    if (const ir::Expr* role_prop = context.prop("role")) {
        const std::optional<std::string_view> text = literal_string(role_prop);
        if (text) {
            context.writer.line(context.variable + "->set_role(" +
                                literal_text(ir::LiteralValue{std::string(*text)}) + ");");
        } else if (!context.is_dynamic_metadata(MetadataField::Role, "role") &&
                   !context.has_item_metadata()) {
            return fail(context.error, "role: a dynamic role has no printable type");
        }
    }
    // The alias tag (`h1`, `p`, ...) a type selector can match (issue #610): static, like `role`.
    if (const ir::Expr* tag_prop = context.prop("tag")) {
        if (const std::optional<std::string_view> text = literal_string(tag_prop)) {
            // ADR-086: a symbol constant, installed with the component's names.
            context.writer.line(context.variable + "->set_element_tag(" +
                                (static_id_text(*text)
                                     ? static_symbol_expr(*text)
                                     : literal_text(ir::LiteralValue{std::string(*text)})) +
                                ");");
        }
    }
    // `part` is the component library's styling API (ADR-047 item 3): a static list of names the
    // host's `::part()` selectors can target. It is never dynamic, like `role`.
    if (const ir::Expr* part_prop = context.prop("part")) {
        const std::optional<std::string_view> text = literal_string(part_prop);
        if (!text) {
            return fail(context.error, "part: a part list is a static string literal");
        }
        context.writer.line(context.variable + "->set_part(" +
                            (static_class_text(*text)
                                 ? static_class_expr(*text)
                                 : literal_text(ir::LiteralValue{std::string(*text)})) +
                            ");");
    }
    return true;
}

bool emit_aria_attributes(NodeEmitContext& context) {
    for (const auto& [name, value] : context.node.props) {
        if (name.rfind("aria-", 0) != 0) {
            continue;
        }
        const std::optional<std::string_view> text = literal_string(value.get());
        if (text) {
            context.writer.line(context.variable + "->set_aria(" +
                                literal_text(ir::LiteralValue{std::string(name)}) + ", " +
                                literal_text(ir::LiteralValue{std::string(*text)}) + ");");
        } else if (!context.is_dynamic_metadata(MetadataField::Aria, name) &&
                   !context.has_item_metadata()) {
            return fail(context.error, name + ": a dynamic aria value has no printable type");
        }
    }
    if (context.node.kind == ir::NodeKind::Path) {
        // `Path.label` is the accessible name; `aria-label` is the channel the accessibility tree
        // resolves it from (accessibility-v1 section 2 name precedence).
        if (!emit_vector_label(context.writer, context.node, context.variable, context.error)) {
            return false;
        }
    }
    if (context.node.kind == ir::NodeKind::Canvas) {
        // `Canvas.label` is the accessible name, like `Path.label` (P18): the foreign surface
        // is an image with a name, or decorative without one. emit_canvas_label owns the
        // non-literal rejection, shaped like emit_vector_label's.
        if (!emit_canvas_label(context.writer, context.node, context.variable, context.error)) {
            return false;
        }
    }
    if (context.node.kind == ir::NodeKind::Image) {
        // `Image.alt` is the accessible name; `alt=""` is decorative (role=presentation).
        emit_image_alt(context.writer, context.node, context.variable);
    }
    if (context.node.kind == ir::NodeKind::Stage) {
        // ADR-126: the text alternative of the 3D scene is the box's accessible name; a literal
        // `alt` is mirrored so a screen reader reads it (an explicit aria-label or role wins).
        const ir::Expr* alt = context.prop("alt");
        const std::optional<std::string_view> text =
            alt != nullptr ? literal_string(alt) : std::nullopt;
        if (text && context.prop("aria-label") == nullptr) {
            context.writer.line(context.variable + "->set_aria(\"aria-label\", " +
                                literal_text(ir::LiteralValue{std::string(*text)}) + ");");
        }
        if (context.prop("role") == nullptr) {
            context.writer.line(context.variable + "->set_role(\"img\");");
        }
    }
    return true;
}

bool emit_inline_style(NodeEmitContext& context) {
    const InlineStyleResolver* resolver = active_inline_style_resolver();
    for (const auto& [name, value] : context.node.style) {
        if (!value) {
            continue;
        }
        if (resolver != nullptr && resolver->resolve_static != nullptr) {
            const std::optional<std::string> literal = static_inline_style_literal(*value);
            if (!literal) {
                // A non-literal style value is applied by apply_state() through its dynamic entry.
                continue;
            }
            std::vector<TypedInlineStyle> typed;
            std::string resolver_error;
            const InlineStyleResolution resolution =
                resolver->resolve_static(resolver->context, name, *literal, typed, resolver_error);
            if (resolution == InlineStyleResolution::Error) {
                fail(context.error,
                     "inline style `" + name + "` on node `" + context.node.id + "` (" +
                         node_location(context.node) +
                         "): " + (resolver_error.empty() ? "invalid value" : resolver_error));
                return false;
            }
            if (resolution == InlineStyleResolution::Resolved && !typed.empty()) {
                for (const TypedInlineStyle& entry : typed) {
                    const std::string value_code =
                        entry.text_literal
                            ? literal_text(ir::LiteralValue{std::string(entry.value_expression)})
                            : entry.value_expression;
                    context.writer.line(context.variable +
                                        "->set_inline_style(tessera::ui::style::PropertyId::" +
                                        entry.property_id + ", " + value_code + ");");
                }
                continue;
            }
            context.writer.line(context.variable + "->set_inline_style_text(" +
                                literal_text(ir::LiteralValue{std::string(name)}) + ", " +
                                literal_text(ir::LiteralValue{*literal}) + ");");
            continue;
        }
        if (!static_text_value(value.get()) || value->kind == ir::ExprKind::Literal) {
            std::string_view text;
            if (const auto* literal = std::get_if<std::string>(&value->literal)) {
                text = *literal;
            }
            if (!text.empty()) {
                context.writer.line(context.variable + "->set_inline_style_text(" +
                                    literal_text(ir::LiteralValue{std::string(name)}) + ", " +
                                    literal_text(ir::LiteralValue{std::string(text)}) + ");");
                continue;
            }
            if (const auto* integer = std::get_if<std::int64_t>(&value->literal)) {
                context.writer.line(context.variable + "->set_inline_style_text(" +
                                    literal_text(ir::LiteralValue{std::string(name)}) + ", " +
                                    literal_text(ir::LiteralValue{std::to_string(*integer)}) +
                                    ");");
                continue;
            }
            if (std::holds_alternative<double>(value->literal)) {
                context.writer.line(context.variable + "->set_inline_style_text(" +
                                    literal_text(ir::LiteralValue{std::string(name)}) + ", " +
                                    literal_text(value->literal) + ");");
                continue;
            }
        }
        // A non-literal style value is applied by apply_state() through its dynamic entry.
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
