// SPDX-License-Identifier: MIT

// `useEffect` lowering (docs/specs/ir-v1.md sections 2 and 6): an annotated effect owns a protected
// region (a Binding); an effect made of setter and service calls runs an inline handler instead
// (#1228; a setter-only cleanup too, #1235), lowered after the body pass so its `handler::N`
// follows every declared handler.

#include "expression_lowering_internal.hpp"
#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/compiler/rules/analyze.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

std::string prefixed(std::string_view prefix, const std::string& name) {
    return std::string(prefix) + name;
}

std::optional<std::string> dependency_id(const rules::ComponentAnalysis& analysis,
                                         const std::string& name) {
    // `feed.status` of a `useResource` binding (pending-ui-v1.md section 3.1).
    if (const std::size_t dot = name.find('.'); dot != std::string::npos) {
        const rules::Symbol* base = analysis.find(name.substr(0, dot));
        if (base != nullptr && base->kind == rules::SymbolKind::Resource) {
            return prefixed("res::", name);
        }
        // `current.id` of a record observable: the dependency is that field's value (#1228).
        if (base != nullptr && base->kind == rules::SymbolKind::Observable) {
            return prefixed("obs::", name);
        }
        return std::nullopt;
    }
    const rules::Symbol* symbol = analysis.find(name);
    if (symbol == nullptr) {
        return std::nullopt;
    }
    switch (symbol->kind) {
    case rules::SymbolKind::Prop:
        return prefixed("prop::", name);
    case rules::SymbolKind::State:
        return prefixed("state::", name);
    case rules::SymbolKind::AnimatedValue:
        return prefixed("anim::", name);
    case rules::SymbolKind::Observable:
        return prefixed("obs::", name);
    default:
        return std::nullopt;
    }
}

} // namespace

void lower_pending_effects(HookState& state, LoweredHooks& out) {
    state.out = &out;
    for (const PendingEffect& pending : state.pending_effects) {
        const jsx::Expr& arrow = *pending.arrow;
        // With a cleanup the arrow's last statement is that `return`, which is no action.
        const std::size_t count = arrow.operands.size() - (pending.cleanup != nullptr ? 1 : 0);
        std::vector<ir::Action> actions = lower_statements(state, arrow, count);
        if (state.error) {
            return;
        }
        if (const std::optional<jsx::Diagnostic> violation =
                check_callback_calls(state.context, {}, actions, arrow.span)) {
            state.error = violation;
            return;
        }
        out.effects[pending.effect].handler = out.add_handler(
            {}, std::move(actions),
            to_source_span(state.context.source_map, arrow.span, state.context.file));
        if (pending.cleanup == nullptr) {
            continue;
        }
        std::vector<ir::Action> cleanup_actions = lower_actions(state, *pending.cleanup);
        if (state.error) {
            return;
        }
        if (const std::optional<jsx::Diagnostic> violation =
                check_callback_calls(state.context, {}, cleanup_actions, pending.cleanup->span)) {
            state.error = violation;
            return;
        }
        out.effects[pending.effect].cleanup = out.add_handler(
            {}, std::move(cleanup_actions),
            to_source_span(state.context.source_map, pending.cleanup->span, state.context.file));
    }
    state.pending_effects.clear();
    state.out = nullptr;
}

void lower_effect_hook(HookState& state, std::size_t index, LoweredHooks& out) {
    const HookLoweringContext& context = state.context;
    const jsx::Statement& statement = context.component.body[index];
    const rules::EffectInfo* info = nullptr;
    for (const rules::EffectInfo& candidate : context.analysis.effects) {
        if (candidate.statement == index) {
            info = &candidate;
            break;
        }
    }
    if (info == nullptr || info->body == nullptr) {
        fail_hook(state, "TESSERA_IR_MALFORMED", "the analysis did not classify this `useEffect`",
                  statement.span);
        return;
    }
    // Every effect body is developer code in a protected region (docs/specs/ir-v1.md section 2
    // requires `handler` to be a binding id), and the only stable region id comes from the
    // annotation. A generated position-based id would break across edits (decision 5).
    // An effect made of setter and service calls only needs no native region (#1228, and
    // its cleanup is one too, #1235): its body becomes an inline handler, like an event handler of
    // the same shape. Its id is the effect's ordinal, since there is no annotation to name it.
    const bool inline_body = statement.bind_id.empty() && info->inline_body;
    if (statement.bind_id.empty() && !inline_body) {
        fail_hook(state, "TESSERA_IR_BINDING",
                  "a `useEffect` needs a `// Note: bind::<id>` annotation: its body is a protected "
                  "region in generated C++, unless it is made of setter and service calls only",
                  statement.span, "add `// Note: bind::<id>` on the line before it");
        return;
    }
    ir::Effect effect;
    effect.id = inline_body ? "effect::inline" + std::to_string(out.effects.size() + 1)
                            : prefixed("effect::", statement.bind_id);
    if (!inline_body) {
        effect.handler = prefixed("bind::", statement.bind_id);
    }
    effect.source = to_source_span(context.source_map, statement.span, context.file);
    for (const std::string& dependency : info->dependencies) {
        const std::optional<std::string> id = dependency_id(context.analysis, dependency);
        if (!id) {
            fail_hook(state, "TESSERA_IR_UNRESOLVED",
                      "effect dependency `" + dependency +
                          "` is not a prop, state variable or animated value",
                      statement.span);
            return;
        }
        effect.deps.push_back(*id);
    }
    if (inline_body) {
        state.pending_effects.push_back(
            PendingEffect{out.effects.size(), info->body, info->cleanup});
        out.effects.push_back(std::move(effect));
        return;
    }
    ir::Binding binding;
    binding.id = effect.handler;
    binding.component = out.component_id;
    binding.kind = ir::BindingKind::Effect;
    binding.source = to_source_span(context.source_map, statement.bind_span, context.file);
    binding.region = statement.bind_id;
    if (info->cleanup != nullptr) {
        effect.cleanup = prefixed("bind::", statement.bind_id + "_cleanup");
        ir::Binding cleanup;
        cleanup.id = effect.cleanup;
        cleanup.component = out.component_id;
        cleanup.kind = ir::BindingKind::Effect;
        cleanup.source = to_source_span(context.source_map, info->cleanup->span, context.file);
        cleanup.region = statement.bind_id + "_cleanup";
        out.bindings.push_back(std::move(cleanup));
    }
    out.bindings.push_back(std::move(binding));
    out.effects.push_back(std::move(effect));
}

} // namespace tessera::compiler::lowering::internal
