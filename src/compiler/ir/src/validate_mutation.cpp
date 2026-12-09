// SPDX-License-Identifier: MIT

// `useMutation` entries (ADR-115, issue #1525): the service, the state cells the lowering added,
// the completion handlers and the invalidated resources must all be declared, so codegen never
// guesses a name.

#include "validate_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace tessera::compiler::ir {
namespace {

bool is_handler(const Component& component, const std::string& id) {
    return std::any_of(component.handlers.begin(), component.handlers.end(),
                       [&](const Handler& handler) { return handler.id == id; });
}

const State* find_state(const Component& component, const std::string& id) {
    for (const State& state : component.state) {
        if (state.id == id) {
            return &state;
        }
    }
    return nullptr;
}

} // namespace

void validate_mutations(ValidationContext& context, const Component& component) {
    for (const Mutation& mutation : component.mutations) {
        validate_span(context, mutation.source, "mutation `" + mutation.id + "`");
        const std::string label = "mutation `" + mutation.id + "`";
        if (!std::any_of(component.services.begin(), component.services.end(),
                         [&](const Service& service) { return service.id == mutation.service; })) {
            context.report("TESSERA_IR_UNRESOLVED",
                           label + " names service `" + mutation.service +
                               "`, which this component does not declare",
                           mutation.source);
        }
        if (mutation.method.empty()) {
            context.report("TESSERA_IR_MALFORMED", label + " names no service method",
                           mutation.source);
        }
        const auto check_state = [&](const std::string& id, std::string_view type) {
            const State* state = find_state(component, id);
            if (state == nullptr || state->type != type) {
                context.report("TESSERA_IR_UNRESOLVED",
                               label + " needs a `" + std::string(type) + "` state cell `" + id +
                                   "`",
                               mutation.source);
            }
        };
        check_state(mutation.pending_state, "bool");
        check_state(mutation.failed_state, "bool");
        check_state(mutation.error_state, "string");
        for (const std::string* handler : {&mutation.on_success, &mutation.on_error}) {
            if (!handler->empty() && !is_handler(component, *handler)) {
                context.report("TESSERA_IR_UNRESOLVED",
                               label + " runs `" + *handler + "`, which is not a handler",
                               mutation.source);
            }
        }
        for (const std::string& id : mutation.invalidates) {
            if (!std::any_of(component.resources.begin(), component.resources.end(),
                             [&](const Resource& resource) { return resource.id == id; })) {
                context.report("TESSERA_IR_UNRESOLVED",
                               label + " invalidates `" + id + "`, which is not a resource",
                               mutation.source);
            }
        }
    }
}

} // namespace tessera::compiler::ir
