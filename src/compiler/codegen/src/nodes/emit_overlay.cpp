// SPDX-License-Identifier: MIT

#include "emit_overlay.hpp"
#include "expr/emit_expr.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::string owned_slot(unsigned ordinal) {
    return "overlay_" + std::to_string(ordinal) + "_owned_";
}
std::string live_member(unsigned ordinal) {
    return "overlay_" + std::to_string(ordinal) + "_live_";
}
std::string host_member(unsigned ordinal) {
    return "overlay_" + std::to_string(ordinal) + "_host_";
}
std::string binding_member(unsigned ordinal) {
    return "overlay_" + std::to_string(ordinal) + "_binding_";
}

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::string string_prop(const ir::Node& node, std::string_view name) {
    const ir::Expr* value = prop_of(node, name);
    if (value == nullptr || value->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&value->literal);
    return text == nullptr ? std::string() : *text;
}

bool bool_prop(const ir::Node& node, std::string_view name, bool& out) {
    const ir::Expr* value = prop_of(node, name);
    if (value == nullptr || value->kind != ir::ExprKind::Literal) {
        return false;
    }
    const auto* flag = std::get_if<bool>(&value->literal);
    if (flag == nullptr) {
        return false;
    }
    out = *flag;
    return true;
}

// A literal number as a C++ float or int literal text; empty when absent.
std::string number_prop(const ir::Node& node, std::string_view name, bool real) {
    const ir::Expr* value = prop_of(node, name);
    if (value == nullptr || value->kind != ir::ExprKind::Literal) {
        return {};
    }
    if (const auto* whole = std::get_if<std::int64_t>(&value->literal)) {
        return std::to_string(*whole) + (real ? ".0f" : "");
    }
    if (const auto* fraction = std::get_if<double>(&value->literal)) {
        return std::to_string(*fraction) + "f";
    }
    return {};
}

std::string layer_enum(const std::string& token) {
    if (token == "modal") {
        return "Modal";
    }
    if (token == "tooltip") {
        return "Tooltip";
    }
    if (token == "toast") {
        return "Toast";
    }
    return "Overlay";
}

std::string side_enum(const std::string& token) {
    if (token == "top") {
        return "Top";
    }
    if (token == "start") {
        return "Start";
    }
    if (token == "end") {
        return "End";
    }
    if (token == "center") {
        return "Center";
    }
    return "Bottom";
}

std::string align_enum(const std::string& token) {
    if (token == "start") {
        return "Start";
    }
    if (token == "end") {
        return "End";
    }
    return "Center";
}

std::string quoted(const std::string& text) {
    return literal_text(ir::LiteralValue{text});
}

} // namespace

bool emit_overlay_node(NodeEmitContext& context) {
    const ir::Node& node = context.node;
    NodeEmitState& state = context.state;
    if (!state.item_out.empty() || state.locals != nullptr) {
        return fail(context.error, "an Overlay (`" + node.id + "`) inside a list template");
    }
    if (node.children.size() != 1) {
        return fail(context.error, "an Overlay (`" + node.id + "`) needs exactly one child");
    }
    context.ordinal = state.next_var;
    ++state.next_id;
    ++state.next_var;
    context.writer.line("// " + node.id +
                        " (an Overlay owns its content; the host mounts it while open)");
    std::string content;
    if (!emit_node(context.writer, node.children.front(), state, content, context.error)) {
        return false;
    }
    context.writer.line("this->" + owned_slot(context.ordinal) + " = std::move(" + content + ");");
    context.variable.clear(); // the parent attaches nothing
    return true;
}

void emit_overlay_fields(CppWriter& writer, const DynamicPlan& plan) {
    for (const OverlaySite& site : plan.overlays) {
        writer.line("// ADR-081: `<Overlay>` " + site.node->id +
                    ". The content subtree is owned here while the host entry is closed.");
        writer.line("std::unique_ptr<tessera::ui::Node> " + owned_slot(site.ordinal) + ";");
        writer.line("tessera::ui::Node* " + live_member(site.ordinal) +
                    " = nullptr; // the content while it sits in the host");
        writer.line("tessera::ui::Node* " + host_member(site.ordinal) +
                    " = nullptr; // the host content root it sits in");
        writer.line("std::unique_ptr<tessera::ui::OverlayBinding> " + binding_member(site.ordinal) +
                    ";");
        if (string_prop(*site.node, "focus") == "first") {
            // The `focusFirst()` action emitter calls this helper by the node's IR id with the
            // `::` stripped (`node::7` -> `overlay_focus_first_node_7`), the same spelling the
            // action side derives, so the ordinal stays in one place (the binding member).
            std::string helper = site.node->id;
            for (char& c : helper) {
                if (c == ':') {
                    c = '_';
                }
            }
            writer.line("bool overlay_focus_first_" + helper + "() { return " +
                        binding_member(site.ordinal) + " && " + binding_member(site.ordinal) +
                        "->focus_first(focus_manager_); }");
        }
    }
}

bool emit_overlay_mount(CppWriter& writer, const ir::Component& component,
                        const std::vector<const ir::Binding*>& bindings, const DynamicPlan& plan,
                        std::string& error) {
    for (const OverlaySite& site : plan.overlays) {
        const ir::Node& node = *site.node;
        const std::string binding = "this->" + binding_member(site.ordinal);
        const std::string live = "this->" + live_member(site.ordinal);
        const std::string host = "this->" + host_member(site.ordinal);
        const std::string owned = "this->" + owned_slot(site.ordinal);
        writer.line("// " + node.id + " (<Overlay>): the binding needs the window's OverlayHost.");
        writer.open(
            "if (auto* overlay_service = std::get<tessera::appfw::OverlayService*>(services_);"
            " overlay_service != nullptr)");
        writer.line("tessera::ui::OverlaySpec base;");
        if (const std::string id = string_prop(node, "id"); !id.empty()) {
            writer.line("base.id = " + quoted(id) + ";");
        }
        writer.line("base.layer = tessera::ui::OverlayLayer::" +
                    layer_enum(string_prop(node, "layer")) + ";");
        if (const std::string priority = number_prop(node, "priority", false); !priority.empty()) {
            writer.line("base.priority = " + priority + ";");
        }
        if (const std::string focus = string_prop(node, "focus"); !focus.empty()) {
            writer.line(std::string("base.focus = tessera::ui::OverlayFocus::") +
                        (focus == "content" ? "Content"
                         : focus == "first" ? "First"
                                            : "None") +
                        ";");
        }
        bool flag = false;
        if (bool_prop(node, "dismissOnEscape", flag)) {
            writer.line(std::string("base.dismiss_on_escape = ") + (flag ? "true" : "false") + ";");
        }
        if (bool_prop(node, "dismissOnOutside", flag)) {
            writer.line(std::string("base.dismiss_on_outside = ") + (flag ? "true" : "false") +
                        ";");
        }
        if (bool_prop(node, "persistent", flag)) {
            writer.line(std::string("base.persistent = ") + (flag ? "true" : "false") + ";");
        }
        if (string_prop(node, "anchorFallback") == "center") {
            writer.line("base.missing_anchor = tessera::ui::OverlayMissingAnchor::Center;");
        }
        if (const std::string anchor_id = string_prop(node, "anchorId"); !anchor_id.empty()) {
            writer.line("base.anchor_id = " + quoted(anchor_id) + ";");
        }
        if (bool_prop(node, "ring", flag)) {
            writer.line(std::string("base.spotlight.ring = ") + (flag ? "true" : "false") + ";");
        }
        if (bool_prop(node, "cutout", flag)) {
            writer.line(std::string("base.spotlight.cutout = ") + (flag ? "true" : "false") + ";");
        }
        if (const std::string padding = number_prop(node, "spotlightPadding", true);
            !padding.empty()) {
            writer.line("base.spotlight.padding = " + padding + ";");
        }
        if (const std::string width = number_prop(node, "ringWidth", true); !width.empty()) {
            writer.line("base.spotlight.ring_width = " + width + ";");
        }
        const std::string side = string_prop(node, "side");
        const std::string align = string_prop(node, "align");
        const std::string gap = number_prop(node, "gap", true);
        if (!side.empty() || !align.empty() || !gap.empty()) {
            // A placement with no anchor is the window edge (ADR-081 decision 3); a ref anchor is
            // added by the binding when the overlay opens.
            writer.line("tessera::ui::OverlayPlacement placement;");
            if (!side.empty()) {
                writer.line("placement.side = tessera::ui::OverlaySide::" + side_enum(side) + ";");
            }
            if (!align.empty()) {
                writer.line("placement.align = tessera::ui::OverlayAlign::" + align_enum(align) +
                            ";");
            }
            if (!gap.empty()) {
                writer.line("placement.gap = " + gap + ";");
            }
            writer.line("base.placement = placement;");
        }
        writer.line(binding + " = std::make_unique<tessera::ui::OverlayBinding>(" +
                    "overlay_service->host(), std::move(base));");
        writer.line(binding + "->set_content([this](tessera::ui::Node& content) {");
        ++writer.indent;
        writer.open("if (" + owned + ")");
        writer.line("content.add_child(std::move(" + owned + "));");
        writer.line(live + " = content.children().back().get();");
        writer.line(host + " = &content;");
        writer.close("");
        --writer.indent;
        writer.line("});");
        writer.line(binding + "->set_unmount([this](tessera::ui::Node& content) {");
        ++writer.indent;
        writer.open("if (" + live + " != nullptr)");
        writer.line(owned + " = content.remove_child(*" + live + ");");
        writer.line(live + " = nullptr;");
        writer.line(host + " = nullptr;");
        writer.close("");
        --writer.indent;
        writer.line("});");
        if (const auto dismiss = node.events.find("onDismiss"); dismiss != node.events.end()) {
            std::string method;
            const std::vector<ir::Param>* params = nullptr;
            if (dismiss->second.rfind("handler::", 0) == 0) {
                const auto handler = std::find_if(
                    component.handlers.begin(), component.handlers.end(),
                    [&](const ir::Handler& entry) { return entry.id == dismiss->second; });
                if (handler == component.handlers.end()) {
                    return fail(error,
                                "`onDismiss` names unknown handler `" + dismiss->second + "`");
                }
                if (!handler->captures.empty()) {
                    return fail(error, "`onDismiss` of `" + node.id + "` reads loop names");
                }
                params = &handler->params;
                method = method_name(handler->id);
            } else {
                const auto entry =
                    std::find_if(bindings.begin(), bindings.end(), [&](const ir::Binding* item) {
                        return item->id == dismiss->second;
                    });
                if (entry == bindings.end()) {
                    return fail(error,
                                "`onDismiss` names unknown binding `" + dismiss->second + "`");
                }
                params = &(*entry)->params;
                method = (*entry)->region;
            }
            if (!params->empty()) {
                return fail(error, "the `onDismiss` handler of `" + node.id + "` takes no payload");
            }
            writer.line(binding + "->set_on_dismiss([this](tessera::ui::OverlayDismissReason) {");
            ++writer.indent;
            writer.line("this->" + method + "(tessera::ui::Event{});");
            --writer.indent;
            writer.line("});");
        }
        writer.close("");
    }
    return true;
}

void emit_overlay_unmount(CppWriter& writer, const DynamicPlan& plan) {
    for (const OverlaySite& site : plan.overlays) {
        const std::string live = "this->" + live_member(site.ordinal);
        const std::string host = "this->" + host_member(site.ordinal);
        const std::string owned = "this->" + owned_slot(site.ordinal);
        writer.line("// " + site.node->id +
                    " (<Overlay>): take the content back, then close the host entry.");
        writer.open("if (this->" + binding_member(site.ordinal) + ")");
        writer.open("if (" + live + " != nullptr && " + host + " != nullptr)");
        writer.line(owned + " = " + host + "->remove_child(*" + live + ");");
        writer.line(live + " = nullptr;");
        writer.line(host + " = nullptr;");
        writer.close("");
        writer.line("this->" + binding_member(site.ordinal) + ".reset();");
        writer.close("");
    }
}

bool emit_overlay_update(CppWriter& writer, const ir::Component& component, const DynamicPlan& plan,
                         std::string& error) {
    for (const OverlaySite& site : plan.overlays) {
        const ir::Node& node = *site.node;
        const ir::Expr* open = prop_of(node, "open");
        if (open == nullptr) {
            return fail(error, "an Overlay (`" + node.id + "`) has no `open` prop");
        }
        const ExprEmission condition = emit_expr(*open, component);
        if (!condition.error.empty()) {
            return fail(error, "the `open` of `" + node.id + "`: " + condition.error);
        }
        const std::string binding = "this->" + binding_member(site.ordinal);
        writer.line("// " + node.id +
                    " (<Overlay>): `open` is the only input that opens or closes it.");
        // Ungated: the binding acts on edges of the value, so an unchanged `open` costs one
        // compare.
        writer.open("if (" + binding + ")");
        if (const std::string anchor = string_prop(node, "anchor"); !anchor.empty()) {
            const std::string ref = "this->" + member_name(anchor);
            writer.line(binding + "->set_anchor(" + ref + " != nullptr ? " + ref + "->id() : 0);");
        }
        // Issue #1616: `anchorId` is a string expression (or a literal written into the static
        // base at mount); a non-empty id retargets a live entry on update.
        if (const ir::Expr* anchor_id = prop_of(node, "anchorId");
            anchor_id != nullptr && anchor_id->kind != ir::ExprKind::Literal) {
            const ExprEmission emitted = emit_expr(*anchor_id, component);
            if (!emitted.error.empty()) {
                return fail(error, "the `anchorId` of `" + node.id + "`: " + emitted.error);
            }
            writer.line(binding + "->set_anchor_id(std::string(" + emitted.text + "));");
        }
        // Issue #1327: `anchorPoint={{ x, y }}` stands in the IR as the two numeric props
        // `anchorPointX`/`anchorPointY`. Written after the ref anchor, because `set_anchor_point`
        // clears the node anchor (and a non-zero `set_anchor` would clear a point written before
        // it), so on an update that carries both the point wins, as at the open edge. A literal
        // coordinate is emitted here too, not at mount: the point is a runtime value that moves,
        // unlike the base spec's static placement.
        if (const ir::Expr* point_x = prop_of(node, "anchorPointX");
            point_x != nullptr && prop_of(node, "anchorPointY") != nullptr) {
            const ir::Expr* point_y = prop_of(node, "anchorPointY");
            const ExprEmission emitted_x = emit_expr(*point_x, component);
            if (!emitted_x.error.empty()) {
                return fail(error, "the `anchorPoint` of `" + node.id + "`: " + emitted_x.error);
            }
            const ExprEmission emitted_y = emit_expr(*point_y, component);
            if (!emitted_y.error.empty()) {
                return fail(error, "the `anchorPoint` of `" + node.id + "`: " + emitted_y.error);
            }
            writer.line(binding + "->set_anchor_point(static_cast<float>(" + emitted_x.text +
                        "), static_cast<float>(" + emitted_y.text + "));");
        }
        // ADR-100: an expression-valued option is handed to the binding before the `open` edge, so
        // the entry that opens this frame reads the current value. A literal was written into the
        // base spec at mount and emits nothing here.
        struct Reactive {
            const char* prop;
            const char* setter;
            const char* wrap_open;
            const char* wrap_close;
        };
        static constexpr Reactive kReactive[] = {
            {"side", "set_side", "tessera::ui::overlay_side_from_token(",
             ", tessera::ui::OverlaySide::Bottom)"},
            {"align", "set_align", "tessera::ui::overlay_align_from_token(",
             ", tessera::ui::OverlayAlign::Center)"},
            {"gap", "set_gap", "static_cast<float>(", ")"},
            {"dismissOnEscape", "set_dismiss_on_escape", "static_cast<bool>(", ")"},
            {"dismissOnOutside", "set_dismiss_on_outside", "static_cast<bool>(", ")"},
            {"persistent", "set_persistent", "static_cast<bool>(", ")"},
        };
        for (const Reactive& option : kReactive) {
            const ir::Expr* value = prop_of(node, option.prop);
            if (value == nullptr || value->kind == ir::ExprKind::Literal) {
                continue;
            }
            const ExprEmission emitted = emit_expr(*value, component);
            if (!emitted.error.empty()) {
                return fail(error, "the `" + std::string(option.prop) + "` of `" + node.id +
                                       "`: " + emitted.error);
            }
            writer.line(binding + "->" + option.setter + "(" + option.wrap_open + emitted.text +
                        option.wrap_close + ");");
        }
        if (string_prop(node, "focus") == "first") {
            // `focusScope={ref}` narrows the descent subtree to the ref's node (a sheet's panel
            // host inside a child that also carries a handle); without it the scope is the
            // Overlay's one child, as before. The ref read falls back to the child while the
            // ref is unassigned, and the binding forwards a live entry's scope on the same
            // write, so a descent requested after the subtree changed sees the new interior.
            const std::string live_now = "this->" + live_member(site.ordinal);
            const std::string owned_now = "this->" + owned_slot(site.ordinal);
            const std::string scope_ref = string_prop(node, "focusScope");
            const std::string fallback = owned_now + " != nullptr ? " + owned_now + "->id() : (" +
                                         live_now + " != nullptr ? " + live_now +
                                         "->id() : tessera::ui::NodeId{0})";
            if (!scope_ref.empty()) {
                const std::string ref = "this->" + member_name(scope_ref);
                writer.line(binding + "->set_first_focusable_id(" + ref + " != nullptr ? " + ref +
                            "->id() : (" + fallback + "));");
            } else {
                writer.line(binding + "->set_first_focusable_id(" + fallback + ");");
            }
        }
        writer.line(binding + "->update(static_cast<bool>(" + condition.text + "));");
        writer.close("");
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
