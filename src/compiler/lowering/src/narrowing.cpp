// SPDX-License-Identifier: MIT

// The walk of the narrowing pass (narrowing.hpp) over a component's nodes and handler actions.

#include "narrowing.hpp"

#include <algorithm>
#include <iterator>

namespace tessera::compiler::lowering::internal {
namespace {

// The facts and names a handler starts with: those of the nodes whose events run it.
struct HandlerScope {
    Facts facts;
    LocalTypes locals;
};

// Drops every fact about a value the component can change, keeping loop items and handler locals.
void forget_cells(Facts& facts) {
    std::erase_if(facts,
                  [](const std::string& path) { return path.find("::") != std::string::npos; });
}

// What one action may change. A setter changes its cell; a call out of the component may change
// anything; the rest change nothing a condition reads.
void forget(Facts& facts, const ir::Action& action) {
    switch (action.kind) {
    case ir::ActionKind::Set:
        if (action.target.starts_with("state::")) {
            std::erase_if(facts, [&](const std::string& path) {
                return path == action.target || path.starts_with(action.target + ".");
            });
        } else {
            forget_cells(facts);
        }
        return;
    case ir::ActionKind::If:
    case ir::ActionKind::AnimSet:
    case ir::ActionKind::ForEach:
    case ir::ActionKind::Try:
    case ir::ActionKind::StopPropagation:
    case ir::ActionKind::PreventDefault:
    case ir::ActionKind::Return:
    case ir::ActionKind::Break:
    case ir::ActionKind::Continue:
        return;
    default:
        forget_cells(facts);
        return;
    }
}

void forget_all(Facts& facts, const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        forget(facts, action);
        ir::for_each_child_list(
            action, [&](const std::vector<ir::Action>& list) { forget_all(facts, list); });
    }
}

class Walk {
public:
    Walk(ir::Component& component, std::span<const ir::RecordType> records)
        : component_(component),
          narrower_(component, records) {}

    void run() {
        for (ir::State& state : component_.state) {
            narrower_.rewrite(state.initial, {}, Position::Value);
        }
        for (ir::AnimatedValue& value : component_.animated_values) {
            narrower_.rewrite(value.initial, {}, Position::Value);
        }
        for (ir::Environment& env : component_.environment) {
            narrower_.rewrite(env.argument, {}, Position::Value);
        }
        for (ir::Resource& resource : component_.resources) {
            narrower_.rewrite(resource.key, {}, Position::Value);
        }
        for (ir::Behavior& behavior : component_.behaviors) {
            for (ir::BehaviorArg& arg : behavior.args) {
                narrower_.rewrite(arg.expr, {}, Position::Value);
            }
        }
        node(component_.root, {});
        handlers();
    }

private:
    void node(ir::Node& node, Facts facts) {
        const LocalTypes outer = narrower_.locals;
        if (node.loop) {
            narrower_.rewrite(node.loop->source, facts, Position::Value);
            std::string source =
                node.loop->source ? narrower_.type_of(*node.loop->source) : std::string();
            bind(node.loop->item,
                 source.starts_with("list<") ? source.substr(5, source.size() - 6) : "", facts);
            bind(node.loop->index, "int", facts);
        }
        if (node.condition) {
            Facts inner = narrower_.assume(*node.condition, facts, true);
            narrower_.rewrite(node.condition, facts, Position::Condition);
            facts = std::move(inner);
        }
        for (ir::ExprPtr* expr : {&node.key, &node.provider_value, &node.slot_index,
                                  &node.component_expr, &node.dynamic_expr}) {
            narrower_.rewrite(*expr, facts, Position::Value);
        }
        for (auto& [name, value] : node.props) {
            narrower_.rewrite(value, facts, Position::Value);
        }
        for (auto& [name, value] : node.style) {
            narrower_.rewrite(value, facts, Position::Value);
        }
        for (ir::ExprPtr& spread : node.spread_props) {
            narrower_.rewrite(spread, facts, Position::Value);
        }
        narrower_.rewrite(node.text, facts, Position::Text);
        for (const auto& [event, handler] : node.events) {
            reached(handler, facts);
        }
        for (ir::Node& child : node.children) {
            this->node(child, facts);
        }
        if (node.fallback) {
            this->node(*node.fallback, facts);
        }
        if (node.item_template) {
            this->node(*node.item_template, facts);
        }
        narrower_.locals = outer;
    }

    void bind(const std::string& name, std::string type, Facts& facts) {
        if (!name.empty()) {
            narrower_.locals[name] = std::move(type);
            facts.erase(name);
        }
    }

    // A handler runs only what every node that names it proves.
    void reached(const std::string& handler, const Facts& facts) {
        const auto found = scopes_.find(handler);
        if (found == scopes_.end()) {
            scopes_.emplace(handler, HandlerScope{facts, narrower_.locals});
            return;
        }
        Facts both;
        std::set_intersection(found->second.facts.begin(), found->second.facts.end(), facts.begin(),
                              facts.end(), std::inserter(both, both.end()));
        found->second.facts = std::move(both);
    }

    // The handlers something other than a node's event also runs: those start with nothing.
    [[nodiscard]] std::set<std::string> run_elsewhere() const {
        std::set<std::string> out;
        for (const ir::Effect& effect : component_.effects) {
            out.insert(effect.handler);
            out.insert(effect.cleanup);
        }
        for (const ir::Behavior& behavior : component_.behaviors) {
            for (const ir::BehaviorArg& arg : behavior.args) {
                out.insert(arg.handler);
            }
        }
        for (const ir::Mutation& mutation : component_.mutations) {
            out.insert(mutation.on_success);
            out.insert(mutation.on_error);
        }
        for (const ir::State& state : component_.state) {
            for (const ir::DispatchCase& entry : state.dispatch) {
                out.insert(entry.handler);
            }
        }
        for (const ir::Handler& handler : component_.handlers) {
            callbacks(handler.actions, out);
        }
        return out;
    }

    static void callbacks(const std::vector<ir::Action>& actions, std::set<std::string>& out) {
        for (const ir::Action& action : actions) {
            out.insert(action.callback);
            out.insert(action.on_complete);
            ir::for_each_child_list(
                action, [&](const std::vector<ir::Action>& list) { callbacks(list, out); });
        }
    }

    void handlers() {
        const std::set<std::string> elsewhere = run_elsewhere();
        for (ir::Handler& handler : component_.handlers) {
            const auto found = scopes_.find(handler.id);
            const bool scoped = found != scopes_.end() && !elsewhere.contains(handler.id);
            narrower_.locals = scoped ? found->second.locals : LocalTypes{};
            Facts facts = scoped ? found->second.facts : Facts{};
            for (const ir::Param& param : handler.params) {
                bind(param.name, param.type, facts);
            }
            bool ends = false;
            actions(handler.actions, std::move(facts), ends);
        }
    }

    // Rewrites `list` and returns what holds after it; `ends` is set when it always leaves.
    Facts actions(std::vector<ir::Action>& list, Facts facts, bool& ends) {
        for (ir::Action& action : list) {
            const bool guarded = action.guard != nullptr;
            const Facts here = guarded ? narrower_.assume(*action.guard, facts, true) : facts;
            const Facts otherwise = guarded ? narrower_.assume(*action.guard, facts, false) : facts;
            narrower_.rewrite(action.guard, facts, Position::Condition);
            if (action.kind == ir::ActionKind::Set && !action.item.empty()) {
                for (const ir::State& state : component_.state) {
                    if (state.id == action.target) {
                        narrower_.locals[action.item] = state.type;
                    }
                }
            }
            narrower_.rewrite(action.value, here, Position::Value);
            for (ir::ExprPtr& arg : action.args) {
                narrower_.rewrite(arg, here, Position::Value);
            }
            switch (action.kind) {
            case ir::ActionKind::If: {
                bool then_ends = false;
                bool else_ends = false;
                Facts after_then = actions(action.then_actions, here, then_ends);
                Facts after_else = actions(action.else_actions, otherwise, else_ends);
                if (then_ends && !else_ends) {
                    facts = std::move(after_else);
                } else if (else_ends && !then_ends) {
                    facts = std::move(after_then);
                } else {
                    Facts both;
                    std::set_intersection(after_then.begin(), after_then.end(), after_else.begin(),
                                          after_else.end(), std::inserter(both, both.end()));
                    facts = std::move(both);
                    ends = ends || (then_ends && else_ends);
                }
                continue;
            }
            case ir::ActionKind::ForEach: {
                // A later pass of the loop sees what an earlier one changed.
                forget_all(facts, action.then_actions);
                const std::string source =
                    action.value ? narrower_.type_of(*action.value) : std::string();
                bind(action.item,
                     source.starts_with("list<") ? source.substr(5, source.size() - 6) : "", facts);
                bool body_ends = false;
                actions(action.then_actions, facts, body_ends);
                continue;
            }
            case ir::ActionKind::Try: {
                // The catch and finally bodies may start after any step of the body.
                bool body_ends = false;
                actions(action.then_actions, here, body_ends);
                forget_all(facts, action.then_actions);
                actions(action.catch_actions, facts, body_ends);
                forget_all(facts, action.catch_actions);
                actions(action.finally_actions, facts, body_ends);
                forget_all(facts, action.finally_actions);
                continue;
            }
            case ir::ActionKind::ViewTransition: {
                bool update_ends = false;
                actions(action.then_actions, here, update_ends);
                break;
            }
            case ir::ActionKind::Return:
            case ir::ActionKind::Break:
            case ir::ActionKind::Continue:
                if (!guarded) {
                    ends = true;
                } else {
                    facts = otherwise;
                }
                continue;
            default:
                break;
            }
            forget(facts, action);
        }
        return facts;
    }

    ir::Component& component_;
    Narrower narrower_;
    std::map<std::string, HandlerScope> scopes_;
};

} // namespace

void narrow_nullables(ir::Component& component, std::span<const ir::RecordType> records) {
    Walk(component, records).run();
}

} // namespace tessera::compiler::lowering::internal
