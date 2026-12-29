// SPDX-License-Identifier: MIT

// The action runner (issue #1533): `run` over `run_flow`, split from evaluator.cpp at the
// file-size limit. A jump ends its list and reports a `Flow`; an `If` passes it through, a
// `ForEach` consumes break/continue (evaluator_list.cpp), and `run` absorbs a return.

#include "operators.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::eval {
namespace {

using detail::fail;

constexpr std::string_view kState = "state::";
constexpr std::string_view kAnim = "anim::";

} // namespace

std::expected<void, EvalError> Evaluator::run(std::span<const ir::Action> actions, Scope& scope) {
    Flow flow = Flow::None;
    const std::size_t outer = run_writes_;
    run_writes_ = writes_.size();
    ++run_depth_;
    auto done = run_flow(actions, scope, flow);
    --run_depth_;
    if (!done && run_depth_ > 0) {
        writes_.resize(run_writes_); // a refused callback leaves its owner's state alone
    }
    run_writes_ = outer;
    if (run_depth_ == 0) {
        commit_writes();
    }
    if (!done) {
        return done;
    }
    // Issue #1533: a return at the top level ends the handler, as the generated jump to the
    // trailer does. A loop jump here has no loop to absorb it: malformed IR, never a silent skip.
    if (flow == Flow::Break || flow == Flow::Continue) {
        return fail("TESSERA_IR_EVAL_MALFORMED", flow == Flow::Break
                                                     ? "a `break` action has no enclosing loop"
                                                     : "a `continue` action has no enclosing loop");
    }
    return {};
}

Value* Evaluator::pending_write(const Scope& scope, std::string_view id) noexcept {
    for (std::size_t i = writes_.size(); i-- > 0;) {
        if (writes_[i].scope == &scope && writes_[i].id == id) {
            return &writes_[i].value;
        }
    }
    return nullptr;
}

void Evaluator::write_state(Scope& scope, const std::string& id, Value value) {
    // Replaced in place, so a loop over a setter stays one entry; an entry of an enclosing run is
    // left alone, because a refused run drops only its own.
    for (std::size_t i = run_writes_; i < writes_.size(); ++i) {
        if (writes_[i].scope == &scope && writes_[i].id == id) {
            writes_[i].value = std::move(value);
            return;
        }
    }
    writes_.push_back({&scope, id, std::move(value)});
}

void Evaluator::commit_writes() {
    for (StateWrite& write : writes_) {
        write.scope->insert_or_assign(std::move(write.id), std::move(write.value));
    }
    writes_.clear();
}

std::expected<void, EvalError> Evaluator::run_flow(std::span<const ir::Action> actions,
                                                   Scope& scope, Flow& flow) {
    flow = Flow::None;
    for (const ir::Action& action : actions) {
        // Issue #1533: a jump ends this list; the enclosing `If`/`ForEach` decides its meaning.
        if (action.kind == ir::ActionKind::Break || action.kind == ir::ActionKind::Continue ||
            action.kind == ir::ActionKind::Return) {
            if (action.kind == ir::ActionKind::Return && action.guard) {
                return fail("TESSERA_IR_EVAL_MALFORMED", "a `return` action carries no guard");
            }
            if (action.guard) {
                auto held = eval(*action.guard, scope, 0);
                if (!held) {
                    return std::unexpected(std::move(held.error()));
                }
                const bool* flag = held->as_bool();
                if (flag == nullptr) {
                    return fail("TESSERA_IR_EVAL_TYPE", "a jump guard must be a bool, got " +
                                                            std::string(type_name(*held)));
                }
                if (!*flag) {
                    continue;
                }
            }
            flow = action.kind == ir::ActionKind::Break      ? Flow::Break
                   : action.kind == ir::ActionKind::Continue ? Flow::Continue
                                                             : Flow::Return;
            return {};
        }
        // ADR-066 item 2: an `If` picks a branch; a false guard means "else", not "skip".
        if (action.kind == ir::ActionKind::If) {
            if (!action.guard) {
                return fail("TESSERA_IR_EVAL_MALFORMED", "an `if` action has no condition");
            }
            auto held = eval(*action.guard, scope, 0);
            if (!held) {
                return std::unexpected(std::move(held.error()));
            }
            const bool* flag = held->as_bool();
            if (flag == nullptr) {
                return fail("TESSERA_IR_EVAL_TYPE", "an `if` condition must be a bool, got " +
                                                        std::string(type_name(*held)));
            }
            auto branch = run_flow(*flag ? action.then_actions : action.else_actions, scope, flow);
            if (!branch) {
                return branch;
            }
            if (flow != Flow::None) {
                return {};
            }
            continue;
        }
        // ADR-151: the preview has no window to animate, so a view transition runs its update at
        // once, which is what a host without a renderer does.
        if (action.kind == ir::ActionKind::ViewTransition) {
            auto update = run_flow(action.then_actions, scope, flow);
            if (!update) {
                return update;
            }
            continue;
        }
        if (action.kind == ir::ActionKind::ForEach) {
            // Break/continue are absorbed by the loop; a return passes through it.
            auto looped = run_for_each(action, scope, flow);
            if (!looped) {
                return looped;
            }
            if (flow != Flow::None) {
                return {};
            }
            continue;
        }
        if (action.guard) {
            auto held = eval(*action.guard, scope, 0);
            if (!held) {
                return std::unexpected(std::move(held.error()));
            }
            const bool* flag = held->as_bool();
            if (flag == nullptr) {
                return fail("TESSERA_IR_EVAL_TYPE",
                            "an action guard must be a bool, got " + std::string(type_name(*held)));
            }
            if (!*flag) {
                continue;
            }
        }
        if (is_host_action(action.kind)) {
            // focus, a callback prop and a service call are effects a host models, not values
            if (auto done = run_host_action(action, scope); !done) {
                return done;
            }
            continue;
        }
        if (!action.value) {
            return fail("TESSERA_IR_EVAL_MALFORMED", "an action has no value expression");
        }
        const bool state_target =
            action.kind == ir::ActionKind::Set && action.target.rfind(kState, 0) == 0;
        const bool anim_target =
            action.kind == ir::ActionKind::AnimSet && action.target.rfind(kAnim, 0) == 0;
        if (!state_target && !anim_target) {
            return fail("TESSERA_IR_EVAL_ACTION_TARGET",
                        "`" + action.target + "` is not a valid target for this action");
        }
        const auto target = scope.find(action.target);
        if (target == scope.end()) {
            return fail("TESSERA_IR_EVAL_UNKNOWN_REF",
                        "`" + action.target + "` is not declared in scope");
        }
        const Value* const pending = state_target ? pending_write(scope, action.target) : nullptr;
        const Value latest = pending != nullptr ? *pending : target->second;
        auto value = [&] {
            if (!state_target || action.item.empty()) {
                return eval(*action.value, scope, 0);
            }
            // The updater `setN(v => v + 1)` reads the latest value, everything else the rendered.
            Scope inner = copy_scope(scope);
            inner.insert_or_assign(action.item, latest);
            return eval(*action.value, inner, 0);
        }();
        if (!value) {
            return std::unexpected(std::move(value.error()));
        }
        // ADR-140 section 3.1 (#1797): the functional setter form `setX(previous => next)` reads
        // the cell's latest value. A function value stored into a cell is not a state value, so
        // only a Set action applies it as an updater.
        if (state_target) {
            if (const FunctionValue* updater = value->as_function();
                updater != nullptr && updater->component == nullptr) {
                if (updater->params.size() > 1) {
                    return fail("TESSERA_IR_EVAL_ARITY",
                                "a state updater takes zero or one parameter");
                }
                std::vector<Value> update_args;
                if (updater->params.size() == 1) {
                    update_args.push_back(latest);
                }
                auto applied = apply_function(*updater, update_args, 0);
                if (!applied) {
                    return std::unexpected(std::move(applied.error()));
                }
                value = std::move(*applied);
            }
        }
        if (target->second.as_float() != nullptr && value->as_int() != nullptr) {
            *value = Value::of_float(value->number());
        }
        // A nullable cell goes between `null` and its value (#1533); the validator checks types.
        if (target->second.data.index() != value->data.index() && !target->second.is_null() &&
            !value->is_null()) {
            return fail("TESSERA_IR_EVAL_TYPE", "`" + action.target + "` holds a " +
                                                    std::string(type_name(target->second)) +
                                                    ", cannot assign a " +
                                                    std::string(type_name(*value)));
        }
        if (auto stored = store(action, target->second, std::move(*value), scope); !stored) {
            return stored;
        }
    }
    return {};
}

} // namespace tessera::compiler::eval
