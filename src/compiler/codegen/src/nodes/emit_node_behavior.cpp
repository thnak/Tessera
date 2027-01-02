// SPDX-License-Identifier: MIT

// How one scene node *behaves* (docs/design/compiler.md section 11): its scene event bindings, the
// controlled-text-field wiring, refs, focusability and focus flags, scroll axis flags, and the
// paint payload (text, inline spans, vector assets) plus the dynamic child-set and item-template
// bookkeeping the child loop and apply_state() depend on. What the node *is* lives in
// emit_node_attributes.cpp; the order both files run in is the call list in emit_node.cpp.

#include "core/painted_text.hpp"
#include "emit_item_captures.hpp"
#include "emit_node_groups.hpp"
#include "events/emit_layout_observe.hpp"
#include "media/emit_image.hpp"
#include "media/emit_vector.hpp"
#include "plan/emit_dynamic_collect.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

void emit_controlled_lookup(NodeEmitContext& context) {
    for (const ControlledInput& input : context.state.controlled_inputs) {
        if (input.ordinal == context.ordinal) {
            context.controlled_input = &input;
            return;
        }
    }
}

bool emit_event_bindings(NodeEmitContext& context) {
    const bool collection_node = context.node.kind == ir::NodeKind::VirtualList ||
                                 context.node.kind == ir::NodeKind::VirtualGrid;
    for (const auto& [jsx_name, target] : context.node.events) {
        (void)target;
        if (context.node.kind == ir::NodeKind::CustomElement) {
            // Manifest and input events are delivered by ElementSceneHost's custom-event sink, not
            // by a scene EventType binding (issue #1432 slice 6; the generated binding path lands
            // with the runtime mounting slice).
            continue;
        }
        if (collection_node && (jsx_name == "onScroll" || jsx_name == "onEndReached")) {
            // Collection-level events are dispatched by the generated scroll_virtual_<n> entry
            // point (emit_virtual_scroll.cpp); they are not scene event bindings.
            continue;
        }
        if (context.controlled_input != nullptr && jsx_name == "onChange") {
            // Wired through TextChangeBinding below, not the generic scene-event adapter.
            continue;
        }
        const EventAdapter* adapter = nullptr;
        for (const EventAdapter& candidate : context.state.adapters) {
            if (candidate.ordinal == context.ordinal && candidate.jsx_name == jsx_name) {
                adapter = &candidate;
                break;
            }
        }
        if (adapter == nullptr) {
            return fail(context.error, "event `" + jsx_name + "` has no adapter");
        }
        if (adapter->size_change) {
            if (context.item_builder) {
                return fail(context.error, "`onSizeChange` inside a list template is not supported "
                                           "yet (a realized row would need its own observation)");
            }
            emit_size_observation_binding(context.writer, context.variable, *adapter);
            continue;
        }
        if (adapter->item_capture) {
            // Issue #1199: the node's context is its item record's adapter object (created and
            // bound by emit_item_capture_build at the end of this node's own emission), not the
            // component.
            continue;
        }
        if (adapter->image_load || adapter->image_load_error) {
            // Installed by the ImageLoadTracker the image paint group arms (#1358), not by
            // bind_event: the outcome comes from the paint sink, not a scene Event.
            continue;
        }
        if (adapter->markdown_link) {
            // Installed by the MarkdownBinding set_link_callback wiring (issue #1615).
            continue;
        }
        if (adapter->media || adapter->lottie) {
            continue; // MediaBinding::on / LottieBinding::on (emit_media.cpp)
        }
        context.writer.line(context.variable +
                            (adapter->capture ? "->bind_capture_event(" : "->bind_event(") +
                            adapter->event_type + ", &" + adapter->function + ", this);");
    }
    return true;
}

void emit_controlled_input_wiring(NodeEmitContext& context) {
    if (context.controlled_input != nullptr) {
        emit_controlled_wiring(context.writer, context.variable, *context.controlled_input);
    }
}

void emit_node_event_capture_bindings(NodeEmitContext& context) {
    if (context.state.item_out.empty() || context.state.capture_adapters == nullptr) {
        return;
    }
    std::string error;
    if (!emit_item_capture_build(context.writer, context.ordinal, context.variable,
                                 context.state.item_out, *context.state.capture_adapters,
                                 *context.state.locals, error)) {
        context.error = error;
    }
}

void emit_ref_assignments(NodeEmitContext& context) {
    for (const ir::Ref& ref : context.state.component.refs) {
        if (ref.target != context.node.id) {
            continue;
        }
        context.writer.line("this->" + member_name(ref.id) + " = " + context.variable + ".get();");
        // `useMergedRefs` (issue #630): one assignment fills every owner the merged ref names, so a
        // component that both forwards a ref and keeps an internal one needs one `ref` attribute.
        for (const std::string& alias : ref.aliases) {
            context.writer.line("this->" + member_name(alias) + " = " + context.variable +
                                ".get();");
        }
    }
}

void emit_focusability(NodeEmitContext& context) {
    if (context.node.kind == ir::NodeKind::Button || context.node.kind == ir::NodeKind::TextInput ||
        context.node.kind == ir::NodeKind::TextArea) {
        context.writer.line(context.variable + "->set_focusable(true);");
    }
    // `tabIndex`/`autoFocus` on a `View`, `Text` or `Scroll` (issue #226). Lowering validated the
    // domain: a literal is 0 (joins the Tab order) or -1 (programmatic and pointer focus only), and
    // the node has a role and a name. An expression is applied by apply_state().
    if (const ir::Expr* tab_index = context.prop("tabIndex");
        tab_index != nullptr && tab_index->kind != ir::ExprKind::Literal) {
        context.writer.line(context.variable + "->set_focusable(true);");
    } else if (tab_index != nullptr) {
        if (const auto* value = std::get_if<std::int64_t>(&tab_index->literal)) {
            context.writer.line(context.variable + "->set_focusable(true);");
            context.writer.line(context.variable + "->set_tab_index(" + std::to_string(*value) +
                                ");");
        }
    }
    if (const ir::Expr* auto_focus = context.prop("autoFocus");
        auto_focus != nullptr && auto_focus->kind == ir::ExprKind::Literal) {
        if (const auto* value = std::get_if<bool>(&auto_focus->literal);
            value != nullptr && *value) {
            context.writer.line(context.variable + "->set_auto_focus(true);");
        }
    }
    // `focusTrap`/`focusGroup` (issue #236): scene-node flags the focus manager reads.
    if (const ir::Expr* trap = context.prop("focusTrap");
        trap != nullptr && trap->kind == ir::ExprKind::Literal) {
        if (const auto* value = std::get_if<bool>(&trap->literal); value != nullptr && *value) {
            context.writer.line(context.variable + "->set_focus_trap(true);");
        }
    }
    if (const ir::Expr* typeahead = context.prop("typeahead");
        typeahead != nullptr && typeahead->kind == ir::ExprKind::Literal) {
        if (const auto* value = std::get_if<bool>(&typeahead->literal);
            value != nullptr && *value) {
            context.writer.line(context.variable + "->set_typeahead(true);");
        }
    }
    // A literal axis is a build-time flag; an expression is applied by apply_state() as dynamic
    // metadata (`emit_focus_group.cpp`), like `role`.
    if (const ir::Expr* group = context.prop("focusGroup");
        group != nullptr && group->kind == ir::ExprKind::Literal) {
        if (const auto* axis = std::get_if<std::string>(&group->literal)) {
            const std::string name = *axis == "horizontal" ? "Horizontal"
                                     : *axis == "vertical" ? "Vertical"
                                     : *axis == "grid"     ? "Grid"
                                                           : "Both";
            context.writer.line(context.variable +
                                "->set_focus_group(tessera::ui::Node::FocusGroup::" + name + ");");
        }
    }
}

void emit_scroll_flags(NodeEmitContext& context) {
    if (context.node.kind != ir::NodeKind::Scroll) {
        return;
    }
    std::string axis = "y";
    const auto found = context.node.props.find("axis");
    if (found != context.node.props.end() && found->second &&
        found->second->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&found->second->literal)) {
            axis = *text;
        }
    }
    context.writer.line(context.variable + "->set_scrollable_x(" +
                        (axis == "x" || axis == "both" ? "true" : "false") + ");");
    context.writer.line(context.variable + "->set_scrollable_y(" +
                        (axis == "y" || axis == "both" ? "true" : "false") + ");");
    // Built-in pinch zoom (issue #1861). `zoomable` opts in; the scale limits are literals so the
    // generated node carries them as constants exactly like the axes. `set_zoom_limits` sanitizes
    // the pair, so a non-numeric value falls back to the defaults instead of failing the build.
    bool zoomable = false;
    const auto zoom_flag = context.node.props.find("zoomable");
    if (zoom_flag != context.node.props.end() && zoom_flag->second &&
        zoom_flag->second->kind == ir::ExprKind::Literal) {
        if (const auto* flag = std::get_if<bool>(&zoom_flag->second->literal)) {
            zoomable = *flag;
        }
    }
    if (zoomable) {
        context.writer.line(context.variable + "->set_zoomable(true);");
        const auto number = [&context](std::string_view name, double fallback) {
            const auto prop = context.node.props.find(std::string(name));
            if (prop == context.node.props.end() || !prop->second ||
                prop->second->kind != ir::ExprKind::Literal) {
                return fallback;
            }
            if (const auto* whole = std::get_if<std::int64_t>(&prop->second->literal)) {
                return static_cast<double>(*whole);
            }
            if (const auto* real = std::get_if<double>(&prop->second->literal)) {
                return *real;
            }
            return fallback;
        };
        const double min_zoom = number("minZoom", 1.0);
        const double max_zoom = number("maxZoom", 4.0);
        context.writer.line(context.variable + "->set_zoom_limits(" + std::to_string(min_zoom) +
                            "f, " + std::to_string(max_zoom) + "f);");
    }
}

bool emit_paint_payload(NodeEmitContext& context) {
    const ir::Expr* paint_expr = painted_text(context.node);
    if (paint_expr == nullptr && context.controlled_input != nullptr) {
        paint_expr = context.controlled_input->value;
    }
    // Inline spans (issue #229): the parent's payload holds the concatenated text plus one
    // (span node id, byte range) entry per child. The entries are emitted while the children are
    // created (their ids are only readable then), so this payload is set after the child loop.
    const bool inline_spans = context.node.kind == ir::NodeKind::Text && paint_expr == nullptr &&
                              !context.node.children.empty();
    if (inline_spans) {
        std::string combined;
        for (const ir::Node& child : context.node.children) {
            const std::optional<std::string> part =
                child.text ? static_text_value(child.text.get()) : std::nullopt;
            if (!part) {
                return fail(context.error,
                            "inline span `" + child.id +
                                "` needs a literal string text (elements-basic.md 2.1)");
            }
            context.span_ranges.emplace_back(combined.size(), combined.size() + part->size());
            combined += *part;
        }
        context.span_paint = "paint_" + context.variable;
        context.writer.line("tessera::ui::PaintData " + context.span_paint + ";");
        context.writer.line(context.span_paint +
                            ".text = " + literal_text(ir::LiteralValue{std::move(combined)}) + ";");
    } else if (const std::optional<std::string> paint_text = static_text_value(paint_expr)) {
        // D9 paint payload: text is visual only (layout/wrap stay paint-side).
        const std::string paint = "paint_" + context.variable;
        context.writer.line("tessera::ui::PaintData " + paint + ";");
        context.writer.line(
            paint + ".text = " + literal_text(ir::LiteralValue{std::string(*paint_text)}) + ";");
        if (const ir::Expr* baseline = context.prop("baselineOffset")) {
            double offset = 0.0;
            bool parsed = false;
            if (baseline->kind == ir::ExprKind::Literal) {
                if (const auto* whole = std::get_if<std::int64_t>(&baseline->literal)) {
                    offset = static_cast<double>(*whole);
                    parsed = true;
                } else if (const auto* real = std::get_if<double>(&baseline->literal)) {
                    offset = *real;
                    parsed = std::isfinite(offset);
                }
            }
            // `baselineOffset` is a number literal only: SVG writes a finite value, and a
            // developer-authored non-number is rejected instead of silently ignored.
            if (!parsed || !std::isfinite(offset)) {
                return fail(
                    context.error,
                    "`Text` node `" + context.node.id +
                        "` has a non-numeric `baselineOffset`; only a finite number literal "
                        "is supported");
            }
            context.writer.line(paint + ".text_style_mut().baseline_offset = static_cast<float>(" +
                                literal_text(baseline->literal) + ");");
        }
        if (context.controlled_input != nullptr && context.controlled_input->wrap_present) {
            // A TextArea's `wrap` (issue #1252) rides the payload so every rebuild keeps it:
            // "word" opts into soft wrap explicitly, "none" keeps the NoWrap default paint
            // already uses for a non-wrapping carrier.
            context.writer.line(
                paint + ".wrap = tessera::ui::PaintWrap::" +
                std::string(context.controlled_input->wrap_none ? "NoWrap" : "Wrap") + ";");
        }
        context.writer.line(context.variable + "->set_paint_data(std::move(" + paint + "));");
        if (context.controlled_input != nullptr) {
            context.writer.line("this->" + context.controlled_input->editor_member + ".set_text(" +
                                literal_text(ir::LiteralValue{std::string(*paint_text)}) + ");");
        }
    } else if (context.text_site != nullptr) {
        // The per-item content pass paints this node from the loop item/index values.
        context.writer.line(context.state.text_out + "[" + std::to_string(context.text_site->site) +
                            "] = " + context.variable + ".get();");
    } else if (context.dynamic) {
        const std::string suffix = std::to_string(context.ordinal);
        context.writer.line("this->text_node_" + suffix + "_ = " + context.variable + ".get();");
    }
    return true;
}

bool emit_image_paint_group(NodeEmitContext& context) {
    if (context.node.kind != ir::NodeKind::Image) {
        return true;
    }
    // A node with `onLoad`/`onError` carries a tracker member (#1358, ADR-098); its paint payload
    // names the tracker as the load observer. The adapters are the source of truth, so a node
    // whose ordinals drift from emit_node's still gets the right member.
    unsigned load_ordinal = 0;
    for (const EventAdapter& adapter : context.state.adapters) {
        if (adapter.ordinal == context.ordinal &&
            (adapter.image_load || adapter.image_load_error)) {
            load_ordinal = adapter.ordinal;
            break;
        }
    }
    return emit_image_paint(context.writer, context.node, context.variable, context.error,
                            load_ordinal);
}

bool emit_path_paint(NodeEmitContext& context) {
    if (context.node.kind != ir::NodeKind::Path) {
        return true;
    }
    // Vector payload: the inline `d`/`viewBox` are synthesized into an embedded SVG asset, which
    // the paint pass decodes and rasterizes through the existing vector chain
    // (docs/design/compiler.md section 11).
    return emit_vector_paint(context.writer, context.node, context.state.component.name,
                             context.ordinal, context.variable, context.error);
}

void emit_dynamic_group_parent(NodeEmitContext& context) {
    if (context.state.plan == nullptr) {
        return;
    }
    const DynamicGroup* group = context.state.plan->group(context.ordinal);
    if (group == nullptr) {
        return;
    }
    if (group->slot_host) {
        return; // emit_component_node assigns it once the callee has built (#1171)
    }
    if (context.state.item_out.empty()) {
        // ADR-133: a Fragment root's variable is already the parent pointer.
        const bool fragment = context.node.kind == ir::NodeKind::Fragment;
        context.writer.line("this->children_parent_" + std::to_string(context.ordinal) +
                            "_ = " + context.variable + (fragment ? ";" : ".get();"));
        return;
    }
    context.writer.line(context.state.item_out + ".group_parent_" +
                        std::to_string(context.ordinal) + " = " + context.variable + ".get();");
}

void emit_span_paint_data(NodeEmitContext& context) {
    if (!context.span_paint.empty()) {
        context.writer.line(context.variable + "->set_paint_data(std::move(" + context.span_paint +
                            "));");
    }
}

void emit_virtual_item_template_skip(NodeEmitContext& context) {
    if (context.virtual_collection == nullptr) {
        return;
    }
    context.writer.line("// " + context.node.item_template->id +
                        " is the virtual item template: build_item_" +
                        std::to_string(context.virtual_collection->ordinal) +
                        "() builds one realized item (bounded window table)");
    context.state.next_id = context.virtual_collection->subtree_end;
    context.state.next_var = context.virtual_collection->subtree_end;
}

} // namespace tessera::compiler::codegen::internal
