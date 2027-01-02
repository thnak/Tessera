// SPDX-License-Identifier: MIT

// Dynamic element metadata application (docs/design/compiler.md section 11): the member name of
// each interpolated metadata field and the node setter apply_state()/apply_item_<n>() call when
// the value changes. Split from interpolation.cpp at the 500-line hard limit.

#include "emit_aria_constants.hpp"
#include "emit_focus_group.hpp"
#include "emit_metadata.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

std::string metadata_member(const DynamicMetadata& entry) {
    std::string base = "meta_" + std::to_string(entry.ordinal) + "_";
    switch (entry.field) {
    case MetadataField::ElementId:
        return base + "id";
    case MetadataField::ClassName:
        return base + "class";
    case MetadataField::Role:
        return base + "role";
    case MetadataField::FocusGroup:
        return base + "focus_group";
    case MetadataField::Style: {
        std::string name = "style_";
        if (entry.name.starts_with("--")) {
            return base + name + custom_property_fragment(entry.name);
        }
        // A leading `-` (`-attr-*`) would give the member a reserved double underscore.
        for (const char c : std::string_view(entry.name).substr(entry.name.starts_with('-'))) {
            name += (c == '-' || c == ':') ? '_' : c;
        }
        return base + name;
    }
    case MetadataField::ImageSrc:
        return base + "src";
    case MetadataField::PathData:
        return base + "d";
    case MetadataField::MarkdownSource:
        return base + "source";
    case MetadataField::TabIndex:
        return base + "tab_index";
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
    case MetadataField::FocusGroup:
        emit_focus_group_apply(writer, node, value);
        break;
    case MetadataField::Aria:
        // An empty dynamic value is no attribute (the preview's `metadata_string` rule): a
        // conditional that yields "" for the forms an attribute does not belong on must leave no
        // pair behind, not an empty one.
        // Line-based: `close(suffix)` already emits `}`, so `"} else {"` unbalances braces.
        writer.line("if (" + value + ".empty()) {");
        ++writer.indent;
        writer.line(node + "->remove_aria(" + aria_key_argument(name) + ");");
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        writer.line(node + "->set_aria(" + aria_key_argument(name) + ", " + value + ");");
        --writer.indent;
        writer.line("}");
        break;
    case MetadataField::ImageSrc:
        // The node borrows the generated string (#1300); the helper re-marks Paint itself.
        writer.line("tessera::ui::paint::apply_image_src(*" + node + ", " + value + ");");
        break;
    case MetadataField::PathData:
        writer.line("tessera::ui::apply_path_data(*" + node + ", " + value + ");");
        break;
    case MetadataField::MarkdownSource:
        // apply_state() applies a Markdown source through its binding member directly; this generic
        // hook has no node pointer that reaches the binding, so it is a no-op here.
        break;
    case MetadataField::TabIndex:
        writer.line(node + "->set_tab_index_text(" + value + ");");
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
        writer.line(node + "->set_inline_style_text(" +
                    literal_text(ir::LiteralValue{std::string(name)}) + ", " + value + ");");
        // The node borrows the generated string, so an in-place SSO reassignment makes the setter
        // see equal views and skip its own Style mark; mark the domain explicitly.
        writer.line(node + "->mark_dirty(tessera::ui::Dirty::Style);");
        break;
    }
    }
}

} // namespace tessera::compiler::codegen::internal
