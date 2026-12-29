// SPDX-License-Identifier: MIT

// ADR-140 section 3.1 (#1797): lowering function values to IR lambdas. An arrow expression,
// `function (...)` expression, local function declaration or module-scope helper becomes one
// IR `lambda` whose body is lowered with its parameters bound and whose block-level `const`
// locals are inlined at each use (decision 8). The evaluator captures the render scope at
// creation, so a closure sees the render-time values (React semantics).

#include "expression_lowering_internal.hpp"
#include "node_lowering_internal.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";
constexpr std::string_view kFunctionValue = "TESSERA_JSX_SUBSET_FUNCTION_VALUE";

// The name resolver of a function body. It delegates the enclosing scope to `outer` (null for a
// module helper, which sees only its parameters and other module declarations) and offers the
// block's `const` locals through `local_binding`, so the reference pass inlines them like any
// other component local.
class BodyNames final : public NameResolver {
public:
    BodyNames(const NameResolver* outer,
              std::vector<std::pair<std::string, const jsx::Expr*>> locals)
        : outer_(outer),
          locals_(std::move(locals)) {}

    [[nodiscard]] std::optional<std::string> resolve(std::string_view name) const override {
        return outer_ != nullptr ? outer_->resolve(name) : std::nullopt;
    }

    [[nodiscard]] std::optional<LocalBinding> local_binding(std::string_view name) const override {
        for (auto it = locals_.rbegin(); it != locals_.rend(); ++it) {
            if (it->first == name && it->second != nullptr) {
                return LocalBinding{it->second, std::string(), std::nullopt};
            }
        }
        return outer_ != nullptr ? outer_->local_binding(name) : std::nullopt;
    }

    [[nodiscard]] bool absent_marker(std::string_view name) const override {
        return outer_ != nullptr && outer_->absent_marker(name);
    }
    [[nodiscard]] std::optional<std::string> declared_type(std::string_view name) const override {
        return outer_ != nullptr ? outer_->declared_type(name) : std::nullopt;
    }

private:
    const NameResolver* outer_ = nullptr;
    std::vector<std::pair<std::string, const jsx::Expr*>> locals_;
};

class ScopedField {
public:
    ScopedField(std::size_t& field, std::size_t value)
        : field_(field),
          saved_(field) {
        field_ = value;
    }
    ~ScopedField() {
        field_ = saved_;
    }
    ScopedField(const ScopedField&) = delete;
    ScopedField& operator=(const ScopedField&) = delete;

private:
    std::size_t& field_;
    std::size_t saved_;
};

class ActiveNamesScope {
public:
    ActiveNamesScope(LoweringState& state, const NameResolver* names)
        : state_(state),
          saved_(state.active_names) {
        state_.active_names = names;
    }
    ~ActiveNamesScope() {
        state_.active_names = saved_;
    }
    ActiveNamesScope(const ActiveNamesScope&) = delete;
    ActiveNamesScope& operator=(const ActiveNamesScope&) = delete;

private:
    LoweringState& state_;
    const NameResolver* saved_ = nullptr;
};

class NamesScopeGuard {
public:
    explicit NamesScopeGuard(LoweringState& state)
        : node_state_(state.node_state) {
        if (node_state_ != nullptr) {
            mark_ = node_state_->names.mark_scope();
        }
    }
    ~NamesScopeGuard() {
        if (node_state_ != nullptr) {
            node_state_->names.restore_scope(*mark_);
        }
    }
    NamesScopeGuard(const NamesScopeGuard&) = delete;
    NamesScopeGuard& operator=(const NamesScopeGuard&) = delete;

    [[nodiscard]] NodeState* state() const noexcept {
        return node_state_;
    }

private:
    NodeState* node_state_ = nullptr;
    std::optional<ComponentNames::ScopeMark> mark_;
};

ir::ExprPtr lower_block_statements(LoweringState& state,
                                   const std::vector<jsx::ExprPtr>& statements, jsx::Span span,
                                   std::string_view owner, const NameResolver* outer) {
    std::vector<std::pair<std::string, const jsx::Expr*>> locals;
    for (const jsx::ExprPtr& statement : statements) {
        if (!statement) {
            fail(state, kMalformed, "a function body has a missing statement", span);
            return nullptr;
        }
        if (statement->kind == jsx::ExprKind::Const) {
            if (statement->text.empty() || statement->operands.size() != 1 ||
                !statement->operands[0]) {
                fail(state, kMalformed, "a function body `const` needs a name and one value", span);
                return nullptr;
            }
            locals.emplace_back(statement->text, statement->operands[0].get());
            continue;
        }
        if (statement->kind != jsx::ExprKind::Return) {
            fail(state, kUnsupported,
                 "a function value body holds `const` declarations and one final `return`; found "
                 "another statement",
                 statement->span,
                 "write the function as a pure expression, or use a setter-call handler");
            return nullptr;
        }
        if (statement->operands.size() != 1 || !statement->operands[0]) {
            fail(state, kMalformed, "`return` in a function value needs a value", statement->span);
            return nullptr;
        }
        NamesScopeGuard names_scope(state);
        if (NodeState* node_state = names_scope.state(); node_state != nullptr) {
            for (const auto& [name, initializer] : locals) {
                node_state->names.add_const_local(name, initializer);
            }
        }
        BodyNames resolver(outer, std::move(locals));
        ActiveNamesScope active(state, &resolver);
        ir::ExprPtr body = lower_expr(state, *statement->operands[0]);
        (void)owner;
        return body;
    }
    fail(state, kMalformed, "a function value body has no `return`", span);
    return nullptr;
}

ir::ExprPtr lower_arrow_body(LoweringState& state, const jsx::Expr& arrow, std::string_view owner,
                             const NameResolver* outer) {
    if (arrow.arrow_block_body) {
        return lower_block_statements(state, arrow.operands, arrow.span, owner, outer);
    }
    if (arrow.operands.size() != 1 || !arrow.operands[0]) {
        fail(state, kMalformed, "a function value needs one body expression", arrow.span);
        return nullptr;
    }
    return lower_expr(state, *arrow.operands[0]);
}

} // namespace

ir::ExprPtr lower_function_body(LoweringState& state, const jsx::Expr* body, std::string_view owner,
                                const NameResolver* outer) {
    if (body == nullptr) {
        fail(state, kMalformed, "a function value has no body", jsx::Span{});
        return nullptr;
    }
    if (body->kind != jsx::ExprKind::Block) {
        return lower_expr(state, *body);
    }
    return lower_block_statements(state, body->operands, body->span, owner, outer);
}

ir::ExprPtr lower_function_value(LoweringState& state, const jsx::Expr& arrow) {
    if (state.context.tier != jsx::Tier::Interpreted) {
        fail(state, kFunctionValue,
             "a function value is a dynamic feature and is interpreted tier only", arrow.span,
             "compile the unit for the interpreted tier (ADR-140), or declare a handler");
        return nullptr;
    }
    if (arrow.kind != jsx::ExprKind::Arrow) {
        fail(state, kMalformed, "only an arrow or function expression lowers to a function value",
             arrow.span);
        return nullptr;
    }
    std::vector<std::string> params;
    bool structured = !arrow.param_bindings.empty();
    std::vector<std::string> bound_locals;
    if (structured) {
        // ADR-140 section 3.3 (#1798): a destructured parameter gets a hidden lambda parameter
        // (`@pN`, which source cannot spell) carrying the value, and each bound local resolves to
        // a chain of `indexGet` calls over it. Plain parameters are represented by empty paths.
        std::size_t arity = 0;
        for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
            arity = std::max(arity, binding.param + 1);
            if (binding.local.empty() || std::find(bound_locals.begin(), bound_locals.end(),
                                                   binding.local) != bound_locals.end()) {
                fail(state, kMalformed, "a function value parameter is empty or duplicated",
                     arrow.span);
                return nullptr;
            }
            bound_locals.push_back(binding.local);
        }
        params.resize(arity);
        for (std::size_t i = 0; i < arity; ++i) {
            const jsx::ParamPatternBinding* plain = nullptr;
            for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
                if (binding.param == i && binding.path.empty()) {
                    plain = &binding;
                    break;
                }
            }
            if (plain != nullptr) {
                params[i] = plain->local;
            } else {
                std::string hidden = "@p" + std::to_string(i);
                while (std::find(bound_locals.begin(), bound_locals.end(), hidden) !=
                       bound_locals.end()) {
                    hidden += "_";
                }
                params[i] = std::move(hidden);
            }
        }
    } else {
        params.reserve(arrow.params.size());
        for (const std::string& param : arrow.params) {
            if (param.empty() || std::find(params.begin(), params.end(), param) != params.end()) {
                fail(state, kMalformed, "a function value parameter is empty or duplicated",
                     arrow.span);
                return nullptr;
            }
            params.push_back(param);
        }
    }
    const NameResolver* outer = resolver_of(state);
    const std::string owner = arrow.text;
    const std::size_t scope_mark = state.scope.size();
    const std::size_t pattern_mark = state.patterns.size();
    if (structured) {
        for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
            if (binding.path.empty()) {
                state.scope.push_back(binding.local);
            } else {
                state.patterns.push_back(LoweringState::PatternReference{
                    binding.local, params[binding.param], binding.path});
            }
        }
    } else {
        for (const std::string& param : params) {
            state.scope.push_back(param);
        }
    }
    const bool named = !owner.empty();
    if (named) {
        state.function_stack.push_back(owner);
    }
    ir::ExprPtr body;
    {
        NamesScopeGuard names_scope(state);
        if (NodeState* node_state = names_scope.state(); node_state != nullptr) {
            for (const std::string& local : structured ? bound_locals : params) {
                node_state->names.add_local(local);
            }
            if (named) {
                node_state->names.add_local(owner);
            }
        }
        body = lower_arrow_body(state, arrow, owner, outer);
    }
    if (named) {
        state.function_stack.pop_back();
    }
    state.scope.resize(scope_mark);
    state.patterns.resize(pattern_mark);
    if (!body) {
        return nullptr;
    }
    ir::ExprPtr lambda = ir::make_lambda(std::move(params), std::move(body));
    lambda->id = owner;
    return lambda;
}

ir::ExprPtr lower_helper_function(LoweringState& state, const FunctionBinding& function) {
    if (state.context.tier != jsx::Tier::Interpreted || function.body == nullptr) {
        fail(state, kUnsupported, "helper `" + function.name + "` is not a function value",
             jsx::Span{});
        return nullptr;
    }
    for (std::size_t i = 0; i + 1 < state.function_stack.size(); ++i) {
        if (state.function_stack[i] == function.name) {
            fail(state, kUnsupported,
                 "module helper `" + function.name + "` is mutually recursive with `" +
                     state.function_stack.back() + "`; only direct recursion is supported",
                 jsx::Span{});
            return nullptr;
        }
    }
    std::vector<std::string> params = function.params;
    const NameResolver* outer = nullptr;
    const std::size_t scope_mark = state.scope.size();
    for (const std::string& param : params) {
        state.scope.push_back(param);
    }
    state.function_stack.push_back(function.name);
    BodyNames no_names(nullptr, {});
    ActiveNamesScope active(state, &no_names);
    ir::ExprPtr body;
    {
        NamesScopeGuard names_scope(state);
        if (NodeState* node_state = names_scope.state(); node_state != nullptr) {
            for (const std::string& param : params) {
                node_state->names.add_local(param);
            }
            node_state->names.add_local(function.name);
        }
        body = lower_function_body(state, function.body, function.name, outer);
    }
    state.function_stack.pop_back();
    state.scope.resize(scope_mark);
    if (!body) {
        return nullptr;
    }
    ir::ExprPtr lambda = ir::make_lambda(std::move(params), std::move(body));
    lambda->id = function.name;
    return lambda;
}

} // namespace tessera::compiler::lowering::internal
