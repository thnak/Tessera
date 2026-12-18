// SPDX-License-Identifier: MIT

#include "optimize_dead_hooks.hpp"
#include "optimize_dead_hooks_clone.hpp"
#include "optimize_dead_hooks_scan.hpp"
#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {
namespace {

constexpr std::string_view kPassName = "dead-hooks";
constexpr std::string_view kPassCode = "TESSERA_OPT_DEAD_HOOKS";
constexpr std::string_view kNoEffectCode = "TESSERA_HOOK_NO_EFFECT";

enum class HookKind : std::uint8_t { State, Effect, Mutation };

std::string_view hook_word(HookKind kind) {
    switch (kind) {
    case HookKind::State:
        return "state";
    case HookKind::Effect:
        return "effect";
    case HookKind::Mutation:
        return "mutation";
    }
    return "hook";
}

struct Finding {
    HookKind kind = HookKind::State;
    std::string id;
    SourceSpan span;
    std::string reason;
    std::string suggestion;
};

struct Elimination {
    std::vector<Finding> findings;
    bool changed = false;
};

Finding state_finding(const Component& component, const std::string& id) {
    return Finding{HookKind::State, id, component.source, "it is written but never read",
                   "read it in JSX, a handler value or an effect; otherwise remove the "
                   "declaration"};
}

Finding effect_finding(const Effect& effect) {
    return Finding{HookKind::Effect, effect.id, effect.source,
                   "its body and cleanup have no actions",
                   "remove the `useEffect`, or give it a setter on a read state, a service call "
                   "or a timer"};
}

Finding mutation_finding(const Mutation& mutation) {
    return Finding{HookKind::Mutation, mutation.id, mutation.source,
                   "it is never called with `mutate`",
                   "call `mutate(...)` from a handler or effect, or remove the `useMutation`"};
}

const Handler* find_handler(const Component& component, const std::string& id) {
    for (const Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

// An effect with an inline handler is empty when neither the body nor the cleanup has an action.
// A `bind::` handler is developer C++ the IR cannot see, so it is never treated as empty.
bool empty_effect(const Component& component, const Effect& effect) {
    if (!starts_with(effect.handler, "handler::")) {
        return false;
    }
    const Handler* body = find_handler(component, effect.handler);
    if (body == nullptr || !body->actions.empty()) {
        return false;
    }
    if (effect.cleanup.empty()) {
        return true;
    }
    if (!starts_with(effect.cleanup, "handler::")) {
        return false;
    }
    const Handler* cleanup = find_handler(component, effect.cleanup);
    return cleanup != nullptr && cleanup->actions.empty();
}

template<class T, class Predicate> bool erase_where(std::vector<T>& items, Predicate drop) {
    const std::size_t before = items.size();
    items.erase(std::remove_if(items.begin(), items.end(), drop), items.end());
    return items.size() != before;
}

// Runs the fixed point over one component. Returns every hook removed (or, on a copy in the
// disabled case, that would be removed) and whether the component changed.
Elimination eliminate_component(IrModule& module, Component& component) {
    Elimination out;
    bool has_bindings = false;
    for (const Binding& binding : module.bindings) {
        has_bindings = has_bindings || binding.component == component.id;
    }
    const bool remove_state = !has_bindings;
    const bool remove_mutation = !has_bindings;
    const bool remove_handlers = !has_bindings;

    std::unordered_set<std::string> removed_states;
    std::unordered_set<std::string> suppressed_states;

    bool progress = true;
    while (progress) {
        progress = false;

        const HandlerGraph graph = analyze_handlers(component, module.bindings, !remove_mutation);

        if (remove_mutation) {
            for (const Mutation& mutation : component.mutations) {
                if (!graph.called_mutations.contains(mutation.id)) {
                    out.findings.push_back(mutation_finding(mutation));
                    for (const std::string* id :
                         {&mutation.pending_state, &mutation.failed_state, &mutation.error_state}) {
                        if (starts_with(*id, "state::")) {
                            suppressed_states.insert(*id);
                        }
                    }
                }
            }
            if (erase_where(component.mutations, [&](const Mutation& mutation) {
                    return graph.called_mutations.find(mutation.id) == graph.called_mutations.end();
                })) {
                out.changed = true;
                progress = true;
            }
        }

        if (remove_handlers && erase_where(component.handlers, [&](const Handler& handler) {
                return !graph.reachable.contains(handler.id);
            })) {
            out.changed = true;
            progress = true;
        }

        if (remove_state) {
            const StateFacts facts = analyze_state(component, module.bindings);
            std::vector<std::string> dead;
            for (const State& state : component.state) {
                if (!facts.reads.contains(state.id) && !facts.pins.contains(state.id)) {
                    dead.push_back(state.id);
                    if (suppressed_states.find(state.id) == suppressed_states.end()) {
                        out.findings.push_back(state_finding(component, state.id));
                    }
                }
            }
            if (!dead.empty()) {
                for (const std::string& id : dead) {
                    removed_states.insert(id);
                }
                if (erase_where(component.state, [&](const State& state) {
                        return std::find(dead.begin(), dead.end(), state.id) != dead.end();
                    })) {
                    out.changed = true;
                    progress = true;
                }
            }
            for (Handler& handler : component.handlers) {
                if (prune_actions(handler.actions, removed_states)) {
                    out.changed = true;
                    progress = true;
                }
            }
        }

        for (std::size_t index = 0; index < component.effects.size();) {
            if (!empty_effect(component, component.effects[index])) {
                ++index;
                continue;
            }
            out.findings.push_back(effect_finding(component.effects[index]));
            component.effects.erase(component.effects.begin() + static_cast<std::ptrdiff_t>(index));
            out.changed = true;
            progress = true;
        }
    }
    return out;
}

void report_findings(RemarkSink& remarks, const std::vector<Finding>& findings, bool disabled) {
    for (const Finding& finding : findings) {
        const std::string what = std::string(hook_word(finding.kind)) + " `" + finding.id + "`";
        remarks.add(Remark{
            std::string(kPassName), disabled ? RemarkKind::Missed : RemarkKind::Applied, kPassCode,
            finding.span, (disabled ? "kept " : "removed ") + what + " because it has no effect",
            disabled ? "the `dead-hooks` pass is switched off" : finding.reason, finding.suggestion,
            false});
        remarks.add(Remark{std::string(kPassName),
                           disabled ? RemarkKind::Missed : RemarkKind::Applied, kNoEffectCode,
                           finding.span, what + " has no effect", finding.reason,
                           finding.suggestion, true});
    }
}

class DeadHooksPass final : public Pass {
public:
    std::string_view name() const override {
        return kPassName;
    }
    std::string_view code() const override {
        return kPassCode;
    }
    PreservedAnalyses preserves() const override {
        return PreservedAnalyses::none();
    }

    PassResult run(IrModule& module, AnalysisManager&, RemarkSink& remarks) override {
        std::vector<Finding> findings;
        bool changed = false;
        for (Component& component : module.components) {
            Elimination result = eliminate_component(module, component);
            changed = result.changed || changed;
            findings.insert(findings.end(), std::make_move_iterator(result.findings.begin()),
                            std::make_move_iterator(result.findings.end()));
        }
        report_findings(remarks, findings, false);
        return changed ? PassResult::Changed : PassResult::Unchanged;
    }

    PassResult run_disabled(IrModule& module, AnalysisManager&, RemarkSink& remarks) override {
        // The checks still run, over a copy, so the warnings do not depend on the switch.
        IrModule copy;
        copy.components = clone_components(module.components);
        copy.bindings = clone_bindings(module.bindings);
        std::vector<Finding> findings;
        for (Component& component : copy.components) {
            Elimination result = eliminate_component(copy, component);
            findings.insert(findings.end(), std::make_move_iterator(result.findings.begin()),
                            std::make_move_iterator(result.findings.end()));
        }
        report_findings(remarks, findings, true);
        return PassResult::Unchanged;
    }
};

} // namespace

std::unique_ptr<Pass> make_dead_hooks_pass() {
    return std::make_unique<DeadHooksPass>();
}

} // namespace tessera::compiler::ir::optimize::internal
