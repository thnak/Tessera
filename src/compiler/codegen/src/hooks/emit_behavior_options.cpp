// SPDX-License-Identifier: MIT

#include "emit_behavior_options.hpp"
#include "emit_behaviors.hpp"
#include "emit_state_set.hpp"
#include "expr/emit_expr.hpp"

#include <algorithm>

namespace tessera::compiler::codegen::internal {
namespace {

bool is_dynamic_option(const ir::BehaviorArg& arg) {
    return arg.handler.empty() && arg.expr.kind != ir::ExprKind::Literal;
}

bool has_dynamic_option(const ir::Behavior& behavior) {
    return !model_backed_behavior(behavior) &&
           std::ranges::any_of(behavior.args, is_dynamic_option);
}

} // namespace

bool has_dynamic_behavior_options(const ir::Component& component) {
    return std::ranges::any_of(component.behaviors, has_dynamic_option);
}

bool emit_behavior_arg_evaluation(CppWriter& writer, const ir::Component& component,
                                  const ir::Behavior& behavior,
                                  const std::vector<CallbackSlot>& callbacks, std::string& error) {
    const std::string member = behavior_member(behavior);
    writer.line("args_" + member + ".clear();");
    for (const ir::BehaviorArg& arg : behavior.args) {
        if (!arg.handler.empty()) {
            writer.line("args_" + member + ".push_back(tessera::ui::behavior::make_handler_arg(" +
                        std::to_string(callback_id(callbacks, arg)) + "));");
            continue;
        }
        const ExprEmission value = emit_expr(arg.expr, component);
        if (!value.error.empty()) {
            error = "behavior `" + behavior.id + "` option `" + arg.name + "`: " + value.error;
            return false;
        }
        writer.line("args_" + member + ".push_back(tessera::ui::behavior::make_arg(" + value.text +
                    "));");
    }
    return true;
}

bool emit_update_behavior_options(CppWriter& writer, const ir::Component& component,
                                  std::string& error) {
    if (!has_dynamic_behavior_options(component)) {
        return true;
    }
    const std::vector<CallbackSlot> callbacks = callback_slots(component);
    writer.open("void " + component.name + "::update_behavior_options()");
    for (const ir::Behavior& behavior : component.behaviors) {
        if (!has_dynamic_option(behavior)) {
            continue;
        }
        if (!emit_behavior_arg_evaluation(writer, component, behavior, callbacks, error)) {
            return false;
        }
        writer.line("this->" + behavior_member(behavior) +
                    ".update(tessera::ui::behavior::ArgsView{args_" + behavior_member(behavior) +
                    "});");
    }
    writer.close("");
    writer.line("");
    return true;
}

void emit_behavior_option_declaration(CppWriter& writer, const ir::Component& component) {
    if (has_dynamic_behavior_options(component)) {
        writer.line(
            "// Re-evaluate the value options at each flush; the engine updates on a change.");
        writer.line("void update_behavior_options();");
    }
}

void emit_behavior_option_update_call(CppWriter& writer, const ir::Component& component) {
    if (has_dynamic_behavior_options(component)) {
        writer.line("update_behavior_options();");
    }
}

void emit_handler_trailer(CppWriter& writer, const ir::Component& component, bool run_effects) {
    // Both read the new state, so they wait for the commit.
    if (has_dynamic_behavior_options(component)) {
        writer.line(after_commit_line("update_behavior_options"));
    }
    if (run_effects && !component.effects.empty()) {
        writer.line(after_commit_line("update_effects"));
    }
    // Deferred, not synchronous: apply_state() rebuilds lists, which destroys the very nodes
    // the running dispatch is bubbling through - the handler's own item included - so a
    // synchronous flush reads freed parts in the bubble phase. Scheduling lands the same
    // update at the next pipeline tick, after dispatch has unwound.
    writer.line("schedule_update();");
}

} // namespace tessera::compiler::codegen::internal
