// SPDX-License-Identifier: MIT

// Text interpolation collection and the generated apply_state()/update() path
// (docs/design/compiler.md section 11). The value typing, formatting helpers and hash/append
// emission live in value_ops.cpp and are shared with the keyed-list item content pass.

#include "emit_controlled.hpp"
#include "emit_dirty.hpp"
#include "emit_dynamic.hpp"
#include "emit_dynamic_plan_util.hpp"
#include "emit_forms.hpp"
#include "emit_overlay.hpp"
#include "emit_stage.hpp"
#include "emit_static_names.hpp"
#include "interpolation.hpp"
#include "painted_text.hpp"
#include "value_ops.hpp"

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

// The interpolation source of a node: its `Text` payload or `Button` caption, or a controlled
// field's value prop.
const ir::Expr* paint_expression(const ir::Node& node) {
    if (const ir::Expr* text = painted_text(node)) {
        return text;
    }
    if (node.kind != ir::NodeKind::TextInput && node.kind != ir::NodeKind::TextArea) {
        return nullptr;
    }
    const auto value = node.props.find("value");
    if (value != node.props.end()) {
        return value->second.get();
    }
    const auto default_value = node.props.find("defaultValue");
    return default_value == node.props.end() ? nullptr : default_value->second.get();
}

bool collect_text(const ir::Node& node, const ir::Component& component,
                  std::span<const ir::RecordType> records, bool in_template, unsigned& ordinal,
                  std::vector<DynamicText>& entries, std::string& error) {
    const unsigned self = ++ordinal;
    if (node.loop) {
        in_template = true; // the whole template subtree is per item (handled by its list)
    }
    if (!in_template) {
        const ir::Expr* text_expr = paint_expression(node);
        if (text_expr != nullptr && !static_text_value(text_expr)) {
            if (!printable_text_expression(*text_expr, component, records)) {
                return fail(error, "text of `" + node.id + "` has no printable C++ type");
            }
            DynamicText entry{self, text_expr};
            if (node.kind == ir::NodeKind::TextArea) {
                const auto wrap_found = node.props.find("wrap");
                if (wrap_found != node.props.end()) {
                    const ir::Expr* wrap = wrap_found->second.get();
                    entry.wrap_mode = 1;
                    if (const auto* mode = std::get_if<std::string>(&wrap->literal)) {
                        entry.wrap_mode = *mode == "none" ? 0 : 1;
                    }
                }
            }
            entries.push_back(entry);
        }
    }
    for (const ir::Node& child : node.children) {
        if (!collect_text(child, component, records, in_template, ordinal, entries, error)) {
            return false;
        }
    }
    // The item template of a virtual collection is not a child (ir-v1 section 3.5) but takes its
    // pre-order ordinals; its text is painted by the per-item content pass, not by apply_state().
    if (node.item_template &&
        !collect_text(*node.item_template, component, records, true, ordinal, entries, error)) {
        return false;
    }
    // A Suspense fallback is numbered right after the content subtree (ADR-067), as in the plan.
    if (node.fallback &&
        !collect_text(*node.fallback, component, records, in_template, ordinal, entries, error)) {
        return false;
    }
    return true;
}

bool collect_metadata(const ir::Node& node, const ir::Component& component,
                      std::span<const ir::RecordType> records, bool in_template, unsigned& ordinal,
                      std::vector<DynamicMetadata>& entries, std::string& error) {
    const unsigned self = ++ordinal;
    if (node.loop) {
        in_template = true;
    }
    // A component reference has no host node of its own: its attributes are props of the callee
    // (bound by the composition path), so there is no node pointer for a metadata binding to use.
    if (!in_template && node.kind != ir::NodeKind::Component) {
        const auto dynamic_value = [&](MetadataField field, const std::string& name,
                                       const ir::Expr* value) -> bool {
            if (value == nullptr) {
                return true;
            }
            if (static_text_value(value)) {
                return true; // a literal string stays inline in build()
            }
            if (!printable_text_expression(*value, component, records)) {
                return fail(error, "dynamic `" + name + "` on `" + node.id +
                                       "` has no printable C++ type");
            }
            entries.push_back(DynamicMetadata{self, field, name, value});
            return true;
        };
        const auto prop = [&](std::string_view name) -> const ir::Expr* {
            const auto found = node.props.find(std::string(name));
            return found == node.props.end() ? nullptr : found->second.get();
        };
        if (!dynamic_value(MetadataField::ElementId, "id", prop("id")) ||
            !dynamic_value(MetadataField::ClassName, "className", prop("className")) ||
            !dynamic_value(MetadataField::Role, "role", prop("role"))) {
            return false;
        }
        for (const auto& [name, value] : node.props) {
            if (name.rfind("aria-", 0) != 0) {
                continue;
            }
            if (!dynamic_value(MetadataField::Aria, name, value.get())) {
                return false;
            }
        }
        for (const auto& [name, value] : node.style) {
            if (!dynamic_value(MetadataField::Style, name, value.get())) {
                return false;
            }
        }
        // A dynamic Image `src` (#1300 decision 4): applied and scheme-checked at run time.
        if (node.kind == ir::NodeKind::Image &&
            !dynamic_value(MetadataField::ImageSrc, "src", prop("src"))) {
            return false;
        }
    }
    for (const ir::Node& child : node.children) {
        if (!collect_metadata(child, component, records, in_template, ordinal, entries, error)) {
            return false;
        }
    }
    // Item templates keep their per-item metadata out of the component-level apply_state() table:
    // the per-item content pass re-applies it from the item record (issue #1240). The recursion
    // still runs to keep ordinals aligned with the other collectors.
    if (node.item_template &&
        !collect_metadata(*node.item_template, component, records, true, ordinal, entries, error)) {
        return false;
    }
    if (node.fallback && !collect_metadata(*node.fallback, component, records, in_template, ordinal,
                                           entries, error)) {
        return false;
    }
    return true;
}

} // namespace

bool collect_dynamic_text(const ir::Node& node, const ir::Component& component,
                          std::span<const ir::RecordType> records, unsigned& ordinal,
                          std::vector<DynamicText>& entries, std::string& error) {
    return collect_text(node, component, records, false, ordinal, entries, error);
}

std::optional<std::string> static_text_value(const ir::Expr* expr) {
    if (expr == nullptr) {
        return std::nullopt;
    }
    if (expr->kind == ir::ExprKind::Literal) {
        if (const auto* text = std::get_if<std::string>(&expr->literal)) {
            return *text;
        }
        return std::nullopt;
    }
    if (expr->kind != ir::ExprKind::Template) {
        return std::nullopt;
    }
    std::string folded;
    for (const ir::TemplatePart& part : expr->parts) {
        if (part.expr) {
            return std::nullopt;
        }
        folded += part.text;
    }
    return folded;
}

std::string metadata_member(const DynamicMetadata& entry) {
    std::string base = "meta_" + std::to_string(entry.ordinal) + "_";
    switch (entry.field) {
    case MetadataField::ElementId:
        return base + "id";
    case MetadataField::ClassName:
        return base + "class";
    case MetadataField::Role:
        return base + "role";
    case MetadataField::Style: {
        std::string name = "style_";
        if (entry.name.starts_with("--")) {
            return base + name + custom_property_fragment(entry.name);
        }
        for (const char c : entry.name) {
            name += (c == '-' || c == ':') ? '_' : c;
        }
        return base + name;
    }
    case MetadataField::ImageSrc:
        return base + "src";
    case MetadataField::Aria: {
        std::string name = "aria_";
        for (const char c : entry.name) {
            name += (c == '-' || c == ':') ? '_' : c;
        }
        return base + name;
    }
    }
    return base;
}

bool collect_dynamic_metadata(const ir::Node& node, const ir::Component& component,
                              std::span<const ir::RecordType> records, unsigned& ordinal,
                              std::vector<DynamicMetadata>& entries, std::string& error) {
    return collect_metadata(node, component, records, false, ordinal, entries, error);
}

bool collect_node_metadata_sites(const ir::Node& node, const ir::Component& component,
                                 std::span<const ir::RecordType> records,
                                 const LocalBindings& locals, unsigned ordinal,
                                 std::vector<ListMetadataSite>& sites, std::string& error) {
    const auto collect = [&](const std::string& name, const ir::Expr* value) -> bool {
        if (value == nullptr || static_text_value(value)) {
            return true; // a literal metadata value stays inline in the item builder
        }
        if (!printable_text_expression(*value, component, records, locals)) {
            return fail(error, "dynamic `" + name + "` on `" + node.id +
                                   "` inside a list template has no printable C++ type");
        }
        sites.push_back(
            plan_detail::metadata_site(ordinal, static_cast<unsigned>(sites.size()), name, value));
        return true;
    };
    if (node.kind != ir::NodeKind::Component) {
        for (const auto& [name, value] : node.props) {
            const bool metadata = name == "id" || name == "className" || name == "role" ||
                                  name.rfind("aria-", 0) == 0 ||
                                  (name == "src" && node.kind == ir::NodeKind::Image);
            if (metadata && !collect(name, value.get())) {
                return false;
            }
        }
        for (const auto& [name, value] : node.style) {
            if (!collect(name, value.get())) {
                return false;
            }
        }
    }
    return true;
}

void emit_metadata_apply(CppWriter& writer, MetadataField field, std::string_view name,
                         std::string_view node_expr, std::string_view value_expr) {
    const std::string node(node_expr);
    const std::string value(value_expr);
    switch (field) {
    case MetadataField::ElementId:
        writer.line(node + "->set_element_id(" + value + ");");
        // The node borrows a view into the generated string: for SSO strings an in-place update
        // can make the setter see equal content and skip its Style mark, so mark the selector
        // domain explicitly (idempotent when the setter already did).
        writer.line(node + "->mark_dirty(tessera::ui::Dirty::Style);");
        break;
    case MetadataField::ClassName:
        writer.line(node + "->set_class_name(" + value + ");");
        writer.line(node + "->mark_dirty(tessera::ui::Dirty::Style);");
        break;
    case MetadataField::Role:
        writer.line(node + "->set_role(" + value + ");");
        break;
    case MetadataField::Aria:
        // An empty dynamic value is no attribute (the preview's `metadata_string` rule): a
        // conditional that yields "" for the forms an attribute does not belong on must leave no
        // pair behind, not an empty one.
        // Line-based: `close(suffix)` already emits `}`, so `"} else {"` unbalances braces.
        writer.line("if (" + value + ".empty()) {");
        ++writer.indent;
        writer.line(node + "->remove_aria(" + literal_text(ir::LiteralValue{std::string(name)}) +
                    ");");
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        writer.line(node + "->set_aria(" + literal_text(ir::LiteralValue{std::string(name)}) +
                    ", " + value + ");");
        --writer.indent;
        writer.line("}");
        break;
    case MetadataField::ImageSrc:
        // The node borrows the generated string (#1300); the helper re-marks Paint itself.
        writer.line("tessera::ui::paint::apply_image_src(*" + node + ", " + value + ");");
        break;
    case MetadataField::Style: {
        // A resolver that knows the property emits the typed property-id setter, which parses the
        // dynamic string once at the call (ADR-085 slice 6); unknown names already failed the node
        // prelude, and a custom property or shorthand keeps the text-name setter.
        if (const InlineStyleResolver* resolver = active_inline_style_resolver();
            resolver != nullptr && resolver->resolve_property != nullptr) {
            std::string property_id;
            std::string resolver_error;
            if (resolver->resolve_property(resolver->context, name, property_id, resolver_error) ==
                    InlineStyleResolution::Resolved &&
                !property_id.empty()) {
                writer.line(node + "->set_inline_style(tessera::ui::style::PropertyId::" +
                            property_id + ", " + value + ");");
                writer.line(node + "->mark_dirty(tessera::ui::Dirty::Style);");
                break;
            }
        }
        writer.line(node + "->set_inline_style(" +
                    literal_text(ir::LiteralValue{std::string(name)}) + ", " + value + ");");
        // The node borrows the generated string, so an in-place SSO reassignment makes the setter
        // see equal views and skip its own Style mark; mark the domain explicitly.
        writer.line(node + "->mark_dirty(tessera::ui::Dirty::Style);");
        break;
    }
    }
}

bool emit_apply_state(CppWriter& writer, const ir::Component& component,
                      std::span<const ir::RecordType> records,
                      const std::vector<DynamicText>& text_entries,
                      const std::vector<DynamicMetadata>& metadata_entries,
                      const std::vector<ControlledInput>& controlled_inputs,
                      const DynamicPlan& plan, const FormPlan& forms, bool has_props,
                      std::string& error, std::span<const ComponentInstance> instances) {
    writer.open("void " + component.name + "::apply_state()");
    // The bits this pass consumes. A setter that fires during the pass raises a bit that is not in
    // the snapshot, so it survives for the next pass (ADR-056 decision 2).
    writer.line("const auto consumed_dirty = dirty_;");
    // Props flow caller -> callee before anything the callee renders is refreshed: the host calls
    // this component's update(), which runs apply_state() and then the child updates.
    if (has_props) {
        writer.line("apply_props();");
    }
    // ADR-133: a multi-root instance's roots are part of this tree, so the props just written
    // repaint them in this pass, not at a later scheduler flush (apply_state is dirty-gated).
    for (const ComponentInstance& instance : instances) {
        if (instance.hostless && !instance.in_template()) {
            writer.line("this->" + instance_member(instance.ordinal) + ".apply_state();");
        }
    }
    // The controller is seeded during build(); its values/errors are re-read after the props.
    emit_form_state_calls(writer, forms);
    // A derived list source (`listFilter`/`listSlice`) is a cached member (issue #830): recompute
    // it here, before the child walks that read it, and only when one of its input cells is dirty.
    // The `ListSource` mask is the source expression's own reads alone, a strictly smaller set than
    // the `ListItem` mask (which also carries the template's content). A `Ref` source has no cache
    // and emits nothing here.
    for (const ListTemplate& list : plan.lists) {
        if (list.is_virtual || list.node == nullptr || !list.node->loop.has_value() ||
            list.node->loop->source == nullptr || !source_needs_cache(*list.node->loop->source)) {
            continue;
        }
        if (open_dirty_gate(writer, plan.dirty, BindingKind::ListSource, list.ordinal, {},
                            "source:" + std::to_string(list.ordinal))) {
            const ExprEmission source = emit_expr(*list.node->loop->source, component);
            if (!source.error.empty()) {
                return fail(error, "the source of `" + list.node->id + "`: " + source.error);
            }
            writer.line(derived_source_member(list.ordinal) + " = " + source.text + ";");
            writer.line(derived_source_set_member(list.ordinal) + " = true;");
            close_dirty_gate(writer, true);
        }
    }
    // The child set first: a newly attached branch or list item owns nodes whose text the
    // interpolation below may then refresh in the same pass. A dynamic set inside a list template
    // is per item and runs in the item content pass instead (docs/design/compiler-node-state.md 4).
    for (const DynamicGroup& group : plan.groups) {
        if (group.in_template()) {
            continue;
        }
        writer.line("apply_children_" + std::to_string(group.parent_ordinal) + "();");
    }
    for (const DynamicText& entry : text_entries) {
        const std::string suffix = std::to_string(entry.ordinal);
        const std::string hash = "hash_" + suffix;
        const bool gated = open_dirty_gate(writer, plan.dirty, BindingKind::Text, entry.ordinal, {},
                                           "text:" + suffix);
        writer.line("std::uint64_t " + hash + " = tessera::ui::kEffectHashSeed;");
        if (!emit_value_ops(writer, *entry.text, component, records, {}, hash, "", error)) {
            return false;
        }
        writer.open("if (!text_node_" + suffix + "_set_ || " + hash + " != text_node_" + suffix +
                    "_hash_)");
        ++writer.indent;
        writer.line("text_node_" + suffix + "_hash_ = " + hash + ";");
        writer.line("text_node_" + suffix + "_set_ = true;");
        writer.line("std::string next_" + suffix + ";");
        if (!emit_value_ops(writer, *entry.text, component, records, {}, "", "next_" + suffix,
                            error)) {
            return false;
        }
        writer.line("text_node_" + suffix + "_value_ = std::move(next_" + suffix + ");");
        writer.line("tessera::ui::PaintData paint_" + suffix + ";");
        writer.line("paint_" + suffix + ".text = text_node_" + suffix + "_value_;");
        if (entry.wrap_mode >= 0) {
            // A TextArea's `wrap` (issue #1252) must survive every rebuild, not just the seed.
            writer.line("paint_" + suffix + ".wrap = tessera::ui::PaintWrap::" +
                        std::string(entry.wrap_mode == 0 ? "NoWrap" : "Wrap") + ";");
        }
        writer.line("text_node_" + suffix + "_->set_paint_data(std::move(paint_" + suffix + "));");
        --writer.indent;
        writer.close("");
        close_dirty_gate(writer, gated);
    }
    for (const DynamicMetadata& entry : metadata_entries) {
        const std::string base = metadata_member(entry);
        const std::string hash = base + "_hash";
        const bool is_style = entry.field == MetadataField::Style;
        const bool gated = open_dirty_gate(
            writer, plan.dirty, is_style ? BindingKind::Style : BindingKind::Metadata,
            entry.ordinal, entry.name,
            (is_style ? "style:" : "meta:") + std::to_string(entry.ordinal) + ":" + entry.name);
        writer.line("std::uint64_t " + hash + " = tessera::ui::kEffectHashSeed;");
        if (!emit_value_ops(writer, *entry.value, component, records, {}, hash, "", error)) {
            return false;
        }
        writer.open("if (!" + base + "_set_ || " + hash + " != " + base + "_hash_)");
        ++writer.indent;
        writer.line(base + "_hash_ = " + hash + ";");
        writer.line(base + "_set_ = true;");
        // ADR-120: a class whose every value is known is a choice among build-time handles, with no
        // string built and nothing interned when it flips.
        if (entry.field == MetadataField::ClassName) {
            std::string choice_error;
            if (const auto choice = closed_class_choice(*entry.value, component, choice_error)) {
                writer.line(base + "_node_->set_class_name(" + *choice + ");");
                --writer.indent;
                writer.close("");
                close_dirty_gate(writer, gated);
                continue;
            }
            if (!choice_error.empty()) {
                return fail(error, choice_error);
            }
        }
        writer.line("std::string next_" + base + ";");
        if (!emit_value_ops(writer, *entry.value, component, records, {}, "", "next_" + base,
                            error)) {
            return false;
        }
        writer.line("if (" + base + "_value_ != next_" + base + ") {");
        ++writer.indent;
        // Move the old buffer out before overwriting: the node borrows a view into `_value_`, so
        // assigning in place would mutate the view before the setter can compare it.
        writer.line("std::string previous_" + base + " = std::move(" + base + "_value_);");
        writer.line(base + "_value_ = std::move(next_" + base + ");");
        emit_metadata_apply(writer, entry.field, entry.name, base + "_node_", base + "_value_");
        --writer.indent;
        writer.close("");
        --writer.indent;
        writer.line("}");
        close_dirty_gate(writer, gated);
    }
    // The editor sync stays ungated: a controlled field whose handler left the state unchanged
    // must still snap back to it.
    emit_controlled_apply(writer, controlled_inputs);
    // ADR-081: the overlays' `open` props go to their bindings after every node they hold is
    // refreshed, so a content that opens in this pass is already current.
    if (!emit_overlay_update(writer, component, plan, error)) {
        return false;
    }
    // ADR-126: each Stage is rebuilt from the current state when its element tree changed.
    emit_stage_update(writer, plan);
    writer.line("dirty_.clear(consumed_dirty);");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
