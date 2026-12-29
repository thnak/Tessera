// SPDX-License-Identifier: MIT

// See library_attribute_lowering.hpp.

#include "library_attribute_lowering.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <string>

namespace tessera::compiler::lowering::internal {
namespace {

// Attributes every lowered tag keeps as written: they are not HTML attributes of the control but
// the framework's own (key, ref, className, automationId).
bool is_framework_attribute(std::string_view name) {
    return name == "key" || name == "ref" || name == "className" || name == "automationId";
}

} // namespace

std::optional<std::string_view> library_attribute_name(NodeState& state, const ElementInfo& info,
                                                       const jsx::JsxAttribute& attribute) {
    const schema::LibraryLowering& lowering = *info.library;
    if (is_framework_attribute(attribute.name)) {
        return std::string_view(attribute.name);
    }
    // The option lists the front end folded from a `<select>`'s children (form_controls.cpp).
    if (attribute.name.starts_with('#')) {
        return std::string_view(attribute.name).substr(1);
    }
    if (attribute.name == "type" && lowering.tag == "input") {
        return std::string_view();
    }
    for (const schema::LibraryAttr& row : lowering.attrs) {
        if (row.name != attribute.name) {
            continue;
        }
        if (row.rename.empty()) {
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                      "`" + attribute.name + "` has no meaning on `<" + std::string(lowering.tag) +
                          ">` in V1",
                      attribute.span, std::string(row.suggestion));
            return std::nullopt;
        }
        return row.rename;
    }
    fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
              "`" + attribute.name + "` is not an attribute of `<" + std::string(lowering.tag) +
                  ">`, which lowers onto the library `" + std::string(lowering.component) + "`",
              attribute.span, "use `className` and the attributes the typings list");
    return std::nullopt;
}

namespace {

// `<details>`: the first `<summary>` child (static text only) is the Disclosure's `summary` prop.
bool lower_details_summary(NodeState& state, const jsx::JsxNode& element, ir::Node& node) {
    for (const jsx::JsxPtr& child : element.children) {
        if (!child || child->kind != jsx::JsxKind::Element || child->tag != "summary") {
            continue;
        }
        std::string text;
        for (const jsx::JsxPtr& part : child->children) {
            if (!part || part->kind != jsx::JsxKind::Text) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "the `<summary>` of a `<details>` holds static text only in V1",
                          part ? part->span : child->span,
                          "use the library `Disclosure` for a richer summary");
                return false;
            }
            text += part->text;
        }
        if (!child->attributes.empty()) {
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                      "a `<summary>` takes no attributes in V1", child->attributes.front().span);
            return false;
        }
        node.props["summary"] = ir::make_literal(std::move(text));
        return true;
    }
    fail_node(state, "TESSERA_IR_UNSUPPORTED", "a `<details>` needs a `<summary>` child",
              element.span, "add `<summary>Title</summary>` as the first child");
    return false;
}

} // namespace

bool finish_library_attributes(NodeState& state, const jsx::JsxNode& element,
                               const ElementInfo& info, ir::Node& node) {
    // A written `value` makes the lowered `Range` controlled (#1072).
    if (!info.library->controlled_when.empty() &&
        node.props.count(std::string(info.library->controlled_when)) == 1) {
        node.props[std::string(info.library->controlled_prop)] = ir::make_literal(true);
    }
    if (info.library->component.starts_with("Html") &&
        node.props.find("label") == node.props.end()) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a `<" + std::string(info.library->tag) +
                      ">` of this kind needs an `aria-label`: it names the control",
                  element.tag_span, "write `aria-label=\"...\"`");
        return false;
    }
    if (info.library->tag == "details") {
        return lower_details_summary(state, element, node);
    }
    if (info.library->tag == "dialog") {
        // `aria-label` becomes the Dialog's required `title` (the region's name and visible
        // heading); without it the dialog would be unnamed. `open` is the only open input; an
        // absent attribute is the browser's closed default rather than an unset bool.
        if (node.props.find("title") == node.props.end()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "a `<dialog>` needs an `aria-label`: the library `Dialog` names its region "
                      "and draws its heading from `title`",
                      element.tag_span, "write `aria-label=\"...\"` or use the library `Dialog`");
            return false;
        }
        if (node.props.find("open") == node.props.end()) {
            node.props["open"] = ir::make_literal(false);
        }
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
