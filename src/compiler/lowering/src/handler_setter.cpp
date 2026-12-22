// SPDX-License-Identifier: MIT

// `setX(value)` and the functional updater `setX(previous => next)` as a `set` action. The updater
// reads the cell's latest pending value, a plain value the rendered ones
// (docs/specs/state-updates-v1.md), so the action keeps the parameter (`Action::item`).

#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "record_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kBodyRule =
    "a state setter takes a value or an updater `previous => next` (jsx-subset-v1.md section 9.2)";

// The `x` of the `useState` statement a setter belongs to.
const rules::Symbol* state_for_setter(const rules::ComponentAnalysis& analysis,
                                      const rules::Symbol& setter) {
    for (const rules::Symbol& symbol : analysis.symbols) {
        if (symbol.kind == rules::SymbolKind::State && symbol.statement == setter.statement) {
            return &symbol;
        }
    }
    return nullptr;
}

// The declared type of a `const [x, setX] = useState<T>(...)` statement, or an empty string when it
// has none or the type has no IR form. The record table decides whether the type names a record.
std::string declared_state_type(const jsx::Statement& declaration) {
    if (declaration.init == nullptr || declaration.init->type_args.empty() ||
        !declaration.init->type_args[0]) {
        return {};
    }
    const std::optional<std::string> written = lower_written_type(*declaration.init->type_args[0]);
    return written.value_or(std::string());
}

std::string lowered_state_type(const HookState& state, std::string_view id) {
    for (const std::vector<ir::State>* const states : {state.states_view, state.context.states}) {
        if (states == nullptr) {
            continue;
        }
        for (const ir::State& cell : *states) {
            if (cell.id == id) {
                return cell.type;
            }
        }
    }
    return {};
}

// For an updater, moves `argument` to its body and binds its parameter in `names`; leaves a plain
// value alone. An interpreted module keeps the arrow: its evaluator applies function values.
bool open_updater(HookState& state, const std::string& cell, const jsx::Expr*& argument,
                  std::string& param, ComponentNames& names) {
    if (argument == nullptr || argument->kind != jsx::ExprKind::Arrow ||
        state.context.tier == jsx::Tier::Interpreted) {
        return true;
    }
    const jsx::Expr& arrow = *argument;
    const jsx::Expr* body = arrow.operands.size() == 1 ? arrow.operands[0].get() : nullptr;
    if (arrow.arrow_block_body && body != nullptr) {
        body = body->kind == jsx::ExprKind::Return && body->operands.size() == 1
                   ? body->operands[0].get()
                   : nullptr;
    }
    if (body == nullptr || arrow.is_async || arrow.params.size() > 1 ||
        !arrow.param_pattern.empty() || !arrow.array_pattern.empty()) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "a state updater takes at most one plain parameter and returns one expression",
                  arrow.span, "write `setX((previous) => next)`");
        return false;
    }
    argument = body;
    // Without a parameter the updater is its value.
    if (!arrow.params.empty()) {
        param = arrow.params[0];
        names.add_local(param, lowered_state_type(state, cell));
    }
    return true;
}

} // namespace

std::optional<ir::Action> lower_setter_call(HookState& state, const jsx::Expr& call,
                                            const jsx::Expr& callee, ComponentNames& names) {
    const rules::Symbol* setter = state.context.analysis.find(callee.text);
    const rules::Symbol* target =
        setter != nullptr ? state_for_setter(state.context.analysis, *setter) : nullptr;
    if (setter == nullptr || setter->kind != rules::SymbolKind::StateSetter || target == nullptr) {
        return std::nullopt; // not a setter reference: the caller reports the body rule
    }
    if (call.operands.size() != 2) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "setter `" + callee.text + "` takes exactly one value", call.span, kBodyRule);
        return std::nullopt;
    }
    // ADR-066 item 3: a record-typed or list-of-record state's setter takes a record value (or a
    // list of record values), which may be an object literal, a local holding one, a spread update
    // or an array of record literals and list spreads. The declared `useState<T>` type decides.
    const jsx::Expr* argument = call.operands[1].get();
    const ComponentNames::ScopeMark outer = names.mark_scope();
    std::string updater;
    if (!open_updater(state, "state::" + target->name, argument, updater, names)) {
        return std::nullopt;
    }
    ir::ExprPtr value;
    if (state.context.records != nullptr && setter->statement != rules::kNoStatement) {
        const jsx::Statement& declaration = state.context.component.body[setter->statement];
        const std::string type = declared_state_type(declaration);
        std::optional<ir::ExprPtr> lowered =
            lower_record_state_setter(state, type, *argument, names);
        if (state.error) {
            return std::nullopt;
        }
        if (lowered) {
            value = std::move(*lowered);
        }
    }
    if (!value) {
        value = lower_component_expression(state, *argument, names);
    }
    names.restore_scope(outer);
    if (!value) {
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = "state::" + target->name;
    action.value = std::move(value);
    action.item = std::move(updater);
    return action;
}

} // namespace tessera::compiler::lowering::internal
