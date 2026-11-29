// SPDX-License-Identifier: MIT

// Issue #1196: the loop names an inline list-template handler reads (`Handler::captures`) have to
// be declared by the templates enclosing the node that binds it. Split out of `validate_node.cpp`,
// which sits at the 500-line limit.

#include "validate_internal.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::ir {

void validate_handler_captures(ValidationContext& context, const ComponentScope& scope,
                               const Node& node, const std::string& event,
                               const std::string& target, const LocalNames& locals) {
    for (const Handler& handler : scope.component->handlers) {
        if (handler.id != target) {
            continue;
        }
        for (const std::string& capture : handler.captures) {
            if (std::find(locals.begin(), locals.end(), capture) == locals.end()) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "event `" + event + "` binds handler `" + target +
                                   "`, which reads the loop name `" + capture +
                                   "` that no enclosing list template declares",
                               node.source);
            }
        }
        return;
    }
}

} // namespace tessera::compiler::ir
