// SPDX-License-Identifier: MIT

// The collection half of the interpolation pass: which nodes carry dynamic text and dynamic element
// metadata, walked in the same pre-order as the node emitter so the ordinals agree.

#include "core/dynamic_path_attribute.hpp"
#include "core/painted_text.hpp"
#include "emit_dynamic_collect.hpp"
#include "emit_dynamic_plan_util.hpp"
#include "expr/value_ops.hpp"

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
            !dynamic_value(MetadataField::Role, "role", prop("role")) ||
            !dynamic_value(MetadataField::FocusGroup, "focusGroup", prop("focusGroup"))) {
            return false;
        }
        // A literal `tabIndex` is set once in build(); an expression is re-applied.
        if (const ir::Expr* tab = prop("tabIndex");
            tab != nullptr && tab->kind != ir::ExprKind::Literal &&
            !dynamic_value(MetadataField::TabIndex, "tabIndex", tab)) {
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
        // A dynamic `strokeDasharray`/`strokeDashoffset` is a style declaration of the node.
        for (const auto& [name, value] : node.props) {
            const std::string_view style = dynamic_path_attribute(node, name, value.get());
            if (!style.empty() &&
                !dynamic_value(MetadataField::Style, std::string(style), value.get())) {
                return false;
            }
        }
        // A dynamic `Path d`: parsed and applied at run time.
        if (node.kind == ir::NodeKind::Path &&
            !dynamic_value(MetadataField::PathData, "d", prop("d"))) {
            return false;
        }
        // Issue #1615: a dynamic Markdown source is reparsed by apply_state() only when it changes.
        if (node.kind == ir::NodeKind::Markdown &&
            !dynamic_value(MetadataField::MarkdownSource, "source", prop("source"))) {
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
                                  name == "focusGroup" || name.rfind("aria-", 0) == 0 ||
                                  (name == "tabIndex" && value->kind != ir::ExprKind::Literal) ||
                                  (name == "src" && node.kind == ir::NodeKind::Image) ||
                                  (name == "d" && node.kind == ir::NodeKind::Path);
            if (metadata && !collect(name, value.get())) {
                return false;
            }
            const std::string_view style = dynamic_path_attribute(node, name, value.get());
            if (!style.empty() && !collect(std::string(style), value.get())) {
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

} // namespace tessera::compiler::codegen::internal
