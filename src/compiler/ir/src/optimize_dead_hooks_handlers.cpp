// SPDX-License-Identifier: MIT

// Handler reachability, state liveness and action pruning for the `dead-hooks` pass (issue #1559
// item 4).

#include "optimize_dead_hooks_scan.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {
namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

std::string state_base(std::string_view id) {
    const std::size_t dot = id.find('.');
    return std::string(id.substr(0, dot));
}

void add_ref(std::unordered_set<std::string>* out, const std::string& id) {
    if (out != nullptr && !id.empty()) {
        out->insert(id);
    }
}

struct HandlerEdge {
    std::unordered_set<std::string> handlers;
    std::unordered_set<std::string> mutations;
};

void scan_preview(const Binding& binding, ScanSink sink) {
    if (!binding.preview) {
        return;
    }
    scan_actions(binding.preview->actions, sink);
    if (binding.preview->return_value) {
        scan_expr(binding.preview->return_value.get(), sink);
    }
}

} // namespace

HandlerGraph analyze_handlers(const Component& component, std::span<const Binding> bindings,
                              bool keep_all_mutations) {
    std::unordered_set<std::string> root_handlers;
    std::unordered_set<std::string> root_mutations;
    ScanSink root_sink;
    root_sink.handler_refs = &root_handlers;
    root_sink.mutation_refs = &root_mutations;

    scan_node(component.root, root_sink);
    for (const Prop& prop : component.props) {
        scan_expr(prop.default_value.get(), root_sink);
    }
    for (const State& state : component.state) {
        scan_expr(state.initial.get(), root_sink);
        for (const DispatchCase& entry : state.dispatch) {
            add_ref(&root_handlers, entry.handler);
        }
    }
    for (const AnimatedValue& value : component.animated_values) {
        scan_expr(value.initial.get(), root_sink);
    }
    for (const Environment& env : component.environment) {
        scan_expr(&env.argument, root_sink);
    }
    for (const Behavior& behavior : component.behaviors) {
        for (const BehaviorArg& arg : behavior.args) {
            scan_expr(&arg.expr, root_sink);
            add_ref(&root_handlers, arg.handler);
        }
    }
    for (const Resource& resource : component.resources) {
        scan_expr(&resource.key, root_sink);
    }
    for (const Effect& effect : component.effects) {
        add_ref(&root_handlers, effect.handler);
        add_ref(&root_handlers, effect.cleanup);
    }
    for (const Binding& binding : bindings) {
        if (binding.component == component.id) {
            scan_preview(binding, root_sink);
        }
    }

    std::unordered_map<std::string, HandlerEdge> edges;
    for (const Handler& handler : component.handlers) {
        HandlerEdge edge;
        ScanSink sink;
        sink.handler_refs = &edge.handlers;
        sink.mutation_refs = &edge.mutations;
        scan_actions(handler.actions, sink);
        edges.emplace(handler.id, std::move(edge));
    }

    HandlerGraph graph;
    std::vector<std::string> queue;
    const auto enqueue = [&](const std::string& id) {
        if (edges.contains(id) && graph.reachable.insert(id).second) {
            queue.push_back(id);
        }
    };
    const auto add_callbacks = [&](const std::string& mutation_id) {
        for (const Mutation& mutation : component.mutations) {
            if (mutation.id == mutation_id) {
                enqueue(mutation.on_success);
                enqueue(mutation.on_error);
            }
        }
    };
    if (keep_all_mutations) {
        for (const Mutation& mutation : component.mutations) {
            add_callbacks(mutation.id);
        }
    }
    for (const std::string& id : root_handlers) {
        enqueue(id);
    }
    for (const std::string& id : root_mutations) {
        if (graph.called_mutations.insert(id).second && !keep_all_mutations) {
            add_callbacks(id);
        }
    }
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const auto found = edges.find(queue[head]);
        if (found == edges.end()) {
            continue;
        }
        for (const std::string& handler : found->second.handlers) {
            enqueue(handler);
        }
        for (const std::string& mutation : found->second.mutations) {
            if (graph.called_mutations.insert(mutation).second && !keep_all_mutations) {
                add_callbacks(mutation);
            }
        }
    }
    return graph;
}

StateFacts analyze_state(const Component& component, std::span<const Binding> bindings) {
    StateFacts facts;
    ScanSink sink;
    sink.state_reads = &facts.reads;
    sink.state_pins = &facts.pins;

    scan_node(component.root, sink);
    for (const Prop& prop : component.props) {
        scan_expr(prop.default_value.get(), sink);
    }
    for (const State& state : component.state) {
        scan_expr(state.initial.get(), sink);
        if (!state.persist_key.empty()) {
            facts.pins.insert(state.id);
        }
    }
    for (const AnimatedValue& value : component.animated_values) {
        scan_expr(value.initial.get(), sink);
    }
    for (const Environment& env : component.environment) {
        scan_expr(&env.argument, sink);
    }
    for (const Behavior& behavior : component.behaviors) {
        for (const BehaviorArg& arg : behavior.args) {
            scan_expr(&arg.expr, sink);
        }
    }
    for (const Resource& resource : component.resources) {
        scan_expr(&resource.key, sink);
    }
    for (const Handler& handler : component.handlers) {
        scan_actions(handler.actions, sink);
    }
    for (const Effect& effect : component.effects) {
        for (const std::string& dep : effect.deps) {
            if (starts_with(dep, "state::")) {
                facts.reads.insert(state_base(dep));
            }
        }
    }
    for (const Mutation& mutation : component.mutations) {
        for (const std::string* id :
             {&mutation.pending_state, &mutation.failed_state, &mutation.error_state}) {
            if (starts_with(*id, "state::")) {
                facts.pins.insert(state_base(*id));
            }
        }
    }
    for (const Binding& binding : bindings) {
        if (binding.component == component.id) {
            scan_preview(binding, sink);
        }
    }
    return facts;
}

bool prune_actions(std::vector<Action>& actions,
                   const std::unordered_set<std::string>& removed_states) {
    bool changed = false;
    for (Action& action : actions) {
        changed = prune_actions(action.then_actions, removed_states) || changed;
        changed = prune_actions(action.else_actions, removed_states) || changed;
        changed = prune_actions(action.catch_actions, removed_states) || changed;
        changed = prune_actions(action.finally_actions, removed_states) || changed;
    }
    std::vector<Action> kept;
    kept.reserve(actions.size());
    for (Action& action : actions) {
        bool drop = false;
        if (action.kind == ActionKind::Set && removed_states.contains(action.target)) {
            drop = true;
        } else if (action.kind == ActionKind::If && action.then_actions.empty() &&
                   action.else_actions.empty()) {
            drop = true;
        } else if (action.kind == ActionKind::ForEach && action.then_actions.empty()) {
            drop = true;
        } else if (action.kind == ActionKind::Try && action.then_actions.empty() &&
                   action.catch_actions.empty() && action.finally_actions.empty()) {
            drop = true;
        }
        if (drop) {
            changed = true;
        } else {
            kept.push_back(std::move(action));
        }
    }
    actions = std::move(kept);
    return changed;
}

} // namespace tessera::compiler::ir::optimize::internal
