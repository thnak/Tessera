// SPDX-License-Identifier: MIT

// Attribute checks split from node_attributes.cpp (keeps that unit inside the source-size limit):
// the `<button type="submit"|"reset">` click-owner rule (issue #1134), independent of the schema
// property vocabulary.

#include "node_lowering_internal.hpp"

#include <string_view>

namespace tessera::compiler::lowering::internal {

// `type="submit"|"reset"` owns the click (#1134): an `onClick` beside it would give one click two
// meanings, whichever attribute is written first.
bool check_button_click_owner(NodeState& state, const jsx::JsxNode& element,
                              const ElementInfo& info) {
    if (info.alias_tag != "button") {
        return true;
    }
    bool owns_click = false;
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        const std::string_view value = attribute.kind == jsx::JsxAttrKind::String
                                           ? std::string_view(attribute.string_value)
                                           : std::string_view();
        owns_click =
            owns_click || (attribute.name == "type" && (value == "submit" || value == "reset"));
    }
    if (!owns_click) {
        return true;
    }
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name == "onClick") {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "a `<button type=\"submit\"|\"reset\">` clicks its form; it cannot also take "
                      "`onClick`",
                      attribute.span, "move the work into the form's `onSubmit`");
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
