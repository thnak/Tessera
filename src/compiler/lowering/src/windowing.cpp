// SPDX-License-Identifier: MIT

#include "windowing.hpp"

#include <string_view>

namespace tessera::compiler::lowering::internal {

bool apply_windowing_attribute(NodeState& state, const jsx::JsxNode& element, ir::Node& node) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name != "windowing") {
            continue;
        }
        const bool literal = attribute.kind == jsx::JsxAttrKind::String;
        const std::string_view value =
            literal ? std::string_view(attribute.string_value) : std::string_view();
        if (!literal || (value != "off" && value != "on" && value != "auto")) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`windowing` is the string \"off\", \"on\" or \"auto\"", attribute.span,
                      "write windowing=\"off\" to keep every row of a list");
            return false;
        }
        for (ir::Node& child : node.children) {
            if (!child.loop || child.loop->windowing.empty()) {
                continue;
            }
            if (value == "off") {
                child.loop->windowing.clear();
            } else if (value == "on") {
                child.loop->windowing = "on";
            }
        }
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
