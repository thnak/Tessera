// SPDX-License-Identifier: MIT

#include "emit_transition.hpp"
#include "events/emit_events.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {

namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

bool has_transition_surface(const ir::Component& component) {
    // `useTransition` always owns a mark, even when nothing is marked yet, because `isPending` is
    // read from it (pending-ui-v1.md section 5).
    for (const ir::Behavior& behavior : component.behaviors) {
        if (behavior.behavior == "transition") {
            return true;
        }
    }
    for (const ir::Handler& handler : component.handlers) {
        for (const ir::Action& action : handler.actions) {
            if (action.transition) {
                return true;
            }
        }
    }
    return false;
}

bool emit_run_marked_set(CppWriter& writer, const ir::Component& component, bool fake_resource,
                         std::string& error) {
    // The marked setter, callable without a scene event: the differential test drives the same
    // generated handler body the Button's click binding runs. The payload is the handler's own
    // typed record, converted from a bare event exactly as the scene adapter does it.
    writer.open("void " + component.name + "::run_marked_set()");
    bool emitted = false;
    for (const ir::Handler& handler : component.handlers) {
        bool marked = false;
        for (const ir::Action& action : handler.actions) {
            marked = marked || action.transition;
        }
        if (!marked) {
            continue;
        }
        bool typed = false;
        std::string param_name;
        if (!payload_signature(handler.params, typed, param_name)) {
            return fail(error, "handler `" + handler.id + "` has an unsupported payload record");
        }
        std::string argument = handler.params.empty() ? "tessera::ui::Event{}" : "{}";
        if (typed) {
            const PayloadRecord* payload = find_payload(handler.params.front().type);
            if (payload == nullptr) {
                return fail(error, "handler `" + handler.id + "` payload record `" +
                                       handler.params.front().type + "` has no C++ record");
            }
            argument = "tessera::ui::" + std::string(payload->converter) + "(tessera::ui::Event{})";
        }
        writer.line(method_name(handler.id) + "(" + argument + ");");
        emitted = true;
    }
    if (!emitted) {
        if (fake_resource) {
            writer.line("(void)pending_resource_;");
        }
    }
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
