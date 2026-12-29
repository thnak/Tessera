// SPDX-License-Identifier: MIT

// Pure project helpers (ADR-128, docs/specs/pure-helpers-v1.md): each declaration is checked and
// folded into one expression over its parameters, then every call is replaced by that expression
// (helper_inline.cpp). Nothing of a helper reaches the rules, the lowering or the IR.

#include "helper_expansion_internal.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::jsx {
namespace internal {
namespace {

constexpr std::string_view kForm = "TESSERA_REACT_HELPER_FORM";
constexpr std::string_view kImpure = "TESSERA_REACT_HELPER_IMPURE";
constexpr std::string_view kCall = "TESSERA_REACT_HELPER_CALL";
constexpr std::string_view kRecursion = "TESSERA_REACT_HELPER_RECURSION";
constexpr std::string_view kSize = "TESSERA_REACT_HELPER_SIZE";

bool is_lowercase(const std::string& name) {
    return !name.empty() && name[0] >= 'a' && name[0] <= 'z';
}

bool is_string_union(const TypeNode& type) {
    return type.kind == TypeKind::Union && !type.children.empty() &&
           std::ranges::all_of(type.children, [](const TypePtr& child) {
               return child && child->kind == TypeKind::StringLiteral;
           });
}

bool is_null_type(const TypeNode& type) {
    return type.kind == TypeKind::Name && type.children.empty() && type.text == "null";
}

// The declared type with same-file aliases of a scalar or union replaced by their target, or null
// when it is not a value type of jsx-subset-v1.md section 5.
TypePtr value_type(const Module& module, const TypeNode& type, std::size_t depth = 0) {
    if (depth > kMaxHelperDepth) {
        return nullptr;
    }
    const auto with = [&](TypePtr copy, std::size_t index) -> TypePtr {
        TypePtr child = value_type(module, *type.children[index], depth + 1);
        if (!child) {
            return nullptr;
        }
        copy->children[index] = std::move(child);
        return copy;
    };
    switch (type.kind) {
    case TypeKind::StringLiteral:
        return clone_type(type);
    case TypeKind::Array:
        return type.children.size() == 1 && type.children[0] ? with(clone_type(type), 0) : nullptr;
    case TypeKind::Union:
        if (is_string_union(type)) {
            return clone_type(type);
        }
        if (type.children.size() == 2 && type.children[0] && type.children[1]) {
            if (is_null_type(*type.children[1])) {
                return with(clone_type(type), 0);
            }
            if (is_null_type(*type.children[0])) {
                return with(clone_type(type), 1);
            }
        }
        return nullptr;
    case TypeKind::Name: {
        constexpr std::string_view kNotValues[] = {"number", "void",   "any",     "unknown",
                                                   "never",  "object", "Function"};
        if (std::ranges::find(kNotValues, type.text) != std::end(kNotValues)) {
            return nullptr;
        }
        if (!type.children.empty()) {
            const bool container = type.text == "Array" || type.text == "ReadonlyArray" ||
                                   type.text == "Record" || type.text == "Map" ||
                                   type.text == "ReadonlyMap";
            return container ? clone_type(type) : nullptr;
        }
        for (const ModuleItem& item : module.items) {
            if (item.kind == ItemKind::TypeAlias && item.name == type.text && item.type &&
                item.type_params.empty()) {
                if (item.type->kind == TypeKind::Name || item.type->kind == TypeKind::Union) {
                    return value_type(module, *item.type, depth + 1);
                }
                break;
            }
        }
        return clone_type(type);
    }
    default:
        return nullptr;
    }
}

// The statements of a branch: a block's operands, or the one statement (`else if`).
std::vector<const Expr*> branch(const Expr& expr) {
    std::vector<const Expr*> out;
    if (expr.kind != ExprKind::Block) {
        out.push_back(&expr);
        return out;
    }
    for (const ExprPtr& child : expr.operands) {
        if (child) {
            out.push_back(child.get());
        }
    }
    return out;
}

bool always_returns(const std::vector<const Expr*>& statements) {
    if (statements.empty()) {
        return false;
    }
    const Expr& last = *statements.back();
    if (last.kind == ExprKind::Return) {
        return true;
    }
    return last.kind == ExprKind::If && last.operands.size() == 3 &&
           always_returns(branch(*last.operands[1])) && always_returns(branch(*last.operands[2]));
}

} // namespace

ExprPtr HelperPass::fold(const std::vector<const Expr*>& statements, std::size_t first,
                         Scope& scope, Span fallback) {
    const std::string name = normalizing_.back();
    const HelperSource& source = sources_.at(name);
    const auto form = [&](std::string message, Span span) -> ExprPtr {
        report(kForm, "helper `" + name + "`: " + message, span,
               "write `const` locals, `if`/`else` and a `return` on every path");
        return nullptr;
    };
    if (first >= statements.size()) {
        return form("every path must end with `return <value>;`", fallback);
    }
    const Expr& statement = *statements[first];
    switch (statement.kind) {
    case ExprKind::Const: {
        if (!statement.array_pattern.empty() || statement.operands.size() != 1 ||
            !statement.operands[0]) {
            return form("destructuring is not supported", statement.span);
        }
        ExprPtr value = clone_expr(*statement.operands[0]);
        resolve(value, scope);
        if (failed_) {
            return nullptr;
        }
        if (statement.type_annotation) {
            if (TypePtr type = value_type(module_, *statement.type_annotation)) {
                value->boundaries.push_back(HelperBoundary{
                    std::move(type), "local `" + statement.text + "` of helper `" + name + "`"});
            }
        }
        measure(*value);
        Scope inner = scope;
        inner.locals[statement.text] = value.get();
        return fold(statements, first + 1, inner, fallback);
    }
    case ExprKind::Return: {
        if (first + 1 != statements.size()) {
            return form("statements after `return` never run", statements[first + 1]->span);
        }
        if (statement.operands.empty() || !statement.operands[0]) {
            return form("`return` needs a value", statement.span);
        }
        ExprPtr value = clone_expr(*statement.operands[0]);
        resolve(value, scope);
        if (failed_) {
            return nullptr;
        }
        value->boundaries.push_back(HelperBoundary{value_type(module_, *source.return_type),
                                                   "return of helper `" + name + "`"});
        return value;
    }
    case ExprKind::If: {
        if (statement.operands.size() < 2 || !statement.operands[0] || !statement.operands[1]) {
            return form("an `if` needs a condition and a branch", statement.span);
        }
        const std::vector<const Expr*> then_branch = branch(*statement.operands[1]);
        const bool has_else = statement.operands.size() == 3 && statement.operands[2];
        const std::vector<const Expr*> else_branch =
            has_else ? branch(*statement.operands[2]) : std::vector<const Expr*>{};
        // `else if` without a last `else` falls through to the statements after the chain.
        const bool falls_through = has_else && !always_returns(else_branch);
        if (!always_returns(then_branch) ||
            (falls_through && statement.operands[2]->kind != ExprKind::If)) {
            return form("every branch of an `if` must return a value", statement.span);
        }
        if (has_else && !falls_through && first + 1 != statements.size()) {
            return form("statements after an `if`/`else` that returns never run",
                        statements[first + 1]->span);
        }
        std::vector<const Expr*> otherwise = else_branch;
        if (!has_else || falls_through) {
            otherwise.insert(otherwise.end(), statements.begin() + static_cast<long>(first) + 1,
                             statements.end());
        }
        ExprPtr test = clone_expr(*statement.operands[0]);
        resolve(test, scope);
        Scope then_scope = scope;
        ExprPtr then_value = failed_ ? nullptr : fold(then_branch, 0, then_scope, statement.span);
        if (!then_value) {
            return nullptr;
        }
        Scope else_scope = scope;
        ExprPtr else_value = fold(otherwise, 0, else_scope, fallback);
        if (!else_value) {
            return nullptr;
        }
        auto conditional = std::make_unique<Expr>();
        conditional->kind = ExprKind::Conditional;
        conditional->span = statement.span;
        conditional->operands.push_back(std::move(test));
        conditional->operands.push_back(std::move(then_value));
        conditional->operands.push_back(std::move(else_value));
        return conditional;
    }
    case ExprKind::ForOf:
    case ExprKind::Switch:
    case ExprKind::Try:
    case ExprKind::BreakContinue:
    case ExprKind::Block:
    case ExprKind::AsyncFunction:
        return form("loops, `switch`, `try` and bare blocks are not supported", statement.span);
    default:
        report(kImpure,
               "helper `" + name +
                   "` has a statement whose value is unused, so it can only be "
                   "there for a side effect",
               statement.span,
               "keep the helper pure, or move the logic to a `// Note: bind::<id>` handler of the "
               "developer class");
        return nullptr;
    }
}

bool HelperPass::check_signature(const HelperSource& source) {
    const ModuleItem& item = *source.item;
    const auto form = [&](const std::string& message) {
        report(kForm, "helper `" + item.name + "`: " + message, item.name_span,
               "write `function " + item.name + "(value: int): string` with value types only");
        return false;
    };
    if (item.props_destructured || !item.type_params.empty()) {
        return form("destructured parameters and type parameters are not supported");
    }
    for (std::size_t i = 0; i < source.params.size(); ++i) {
        if (source.params[i].empty() || source.param_types[i] == nullptr) {
            return form("every parameter needs a name and a type");
        }
        if (!value_type(module_, *source.param_types[i])) {
            return form("parameter `" + source.params[i] +
                        "` needs a value type; `number` and function types are not accepted");
        }
    }
    if (source.return_type == nullptr || !value_type(module_, *source.return_type)) {
        return form("it needs a return type that is a value type");
    }
    return true;
}

std::shared_ptr<const HelperTemplate> HelperPass::normalize(const std::string& name, Span use) {
    if (const auto done = module_.helpers.find(name); done != module_.helpers.end()) {
        return done->second;
    }
    if (std::ranges::find(normalizing_, name) != normalizing_.end()) {
        report(kRecursion, "helper `" + name + "` calls itself, directly or through another helper",
               use, "write the loop in a `// Note: bind::<id>` handler, or use `reduce`");
        return nullptr;
    }
    if (normalizing_.size() >= kMaxHelperDepth) {
        report(kSize,
               "helper calls nest deeper than " + std::to_string(kMaxHelperDepth) + " levels", use,
               "merge some of the helpers");
        return nullptr;
    }
    const HelperSource& source = sources_.at(name);
    ModuleItem& item = *source.item;
    const std::size_t nodes = nodes_;
    const std::size_t depth = depth_;
    const bool failed = failed_;
    nodes_ = 0;
    depth_ = 1;
    failed_ = false;
    normalizing_.push_back(name);

    std::shared_ptr<HelperTemplate> out;
    if (!item.helper_error.empty()) {
        report(item.helper_impure ? kImpure : kForm, "helper `" + name + "`: " + item.helper_error,
               item.helper_error_span, "a helper body is `const` locals, `if`/`else` and `return`");
    } else if (check_signature(source)) {
        // The statements of a function body or a block arrow; an expression arrow is its return.
        std::vector<const Expr*> statements;
        Expr returned;
        if (item.helper_body) {
            statements = branch(*item.helper_body);
        } else if (item.init->arrow_block_body) {
            for (const ExprPtr& child : item.init->operands) {
                if (child) {
                    statements.push_back(child.get());
                }
            }
        } else if (!item.init->operands.empty() && item.init->operands[0]) {
            returned.kind = ExprKind::Return;
            returned.span = item.init->operands[0]->span;
            returned.operands.push_back(clone_expr(*item.init->operands[0]));
            statements.push_back(&returned);
        }
        Scope scope;
        scope.closed = true;
        scope.bound.insert(source.params.begin(), source.params.end());
        ExprPtr body = fold(statements, 0, scope, item.name_span);
        if (body && !failed_) {
            const std::size_t size = measure(*body);
            if (size > kMaxHelperNodes || body->height > kMaxHelperHeight) {
                report(kSize,
                       "helper `" + name + "` folds to " + std::to_string(size) +
                           " expression nodes, more than " + std::to_string(kMaxHelperNodes) +
                           " or deeper than " + std::to_string(kMaxHelperHeight),
                       item.name_span, "split the helper");
            } else {
                out = std::make_shared<HelperTemplate>();
                out->name = name;
                out->params = source.params;
                for (const TypeNode* type : source.param_types) {
                    out->param_types.push_back(value_type(module_, *type));
                }
                out->body = std::move(body);
                out->nodes = size;
                out->depth = depth_;
                out->exported = item.exported;
            }
        }
    }

    normalizing_.pop_back();
    nodes_ = nodes;
    depth_ = depth;
    failed_ = failed || out == nullptr;
    module_.helpers.emplace(name, out);
    return out;
}

void HelperPass::declare() {
    std::vector<std::string> order;
    for (const ModuleItem& item : module_.items) {
        if (item.kind == ItemKind::Import) {
            for (const ImportName& name : item.names) {
                imported_names_.emplace(name.local());
            }
        }
    }
    for (ModuleItem& item : module_.items) {
        HelperSource source;
        source.item = &item;
        if (item.kind == ItemKind::Helper && item.body.empty() &&
            (item.helper_body || !item.helper_error.empty())) {
            for (const HelperParam& param : item.helper_params) {
                source.params.push_back(param.name);
                source.param_types.push_back(param.type.get());
            }
            source.return_type = item.type.get();
        } else if (item.kind == ItemKind::Const && item.init &&
                   item.init->kind == ExprKind::Arrow && is_lowercase(item.name)) {
            const Expr& arrow = *item.init;
            const TypeNode* result = arrow.return_type.get();
            const bool typed =
                result != nullptr && !(result->kind == TypeKind::Name && result->text == "void") &&
                !item.type && !arrow.is_async && arrow.param_types.size() == arrow.params.size() &&
                std::ranges::all_of(arrow.param_types,
                                    [](const TypePtr& type) { return type != nullptr; });
            if (!typed) {
                untyped_.insert(item.name);
                continue;
            }
            source.params = arrow.params;
            for (const TypePtr& type : arrow.param_types) {
                source.param_types.push_back(type.get());
            }
            source.return_type = result;
        } else {
            if (item.kind == ItemKind::Const && item.init) {
                constants_.emplace(item.name, item.init.get());
            }
            continue;
        }
        if (module_.imported_helpers.contains(item.name) || sources_.contains(item.name)) {
            report(kForm, "helper `" + item.name + "` is declared twice", item.name_span,
                   "rename one of them");
            continue;
        }
        order.push_back(item.name);
        sources_.emplace(item.name, std::move(source));
    }
    // Every declaration is checked, used or not, so a rejected form is reported without a call.
    for (const std::string& name : order) {
        failed_ = false;
        normalize(name, sources_.at(name).item->name_span);
    }
    // A helper is no longer a constant or a function value to the passes that follow.
    for (const auto& [name, source] : sources_) {
        source.item->kind = ItemKind::Helper;
        source.item->helper_body.reset();
    }
}

void HelperPass::expand_module() {
    for (ModuleItem& item : module_.items) {
        nodes_ = 0;
        failed_ = false;
        if (item.kind == ItemKind::Const && item.init) {
            const auto call = [this](const auto& self, const Expr& expr) -> void {
                if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
                    expr.operands[0]->kind == ExprKind::Identifier &&
                    is_helper_name(expr.operands[0]->text)) {
                    report(kCall,
                           "a module constant cannot call helper `" + expr.operands[0]->text + "`",
                           expr.span, "call it where the constant is read");
                    return;
                }
                for (const ExprPtr& operand : expr.operands) {
                    if (operand && operand->kind != ExprKind::Arrow) {
                        self(self, *operand);
                    }
                }
            };
            call(call, *item.init);
            continue;
        }
        // A component, or a reducer (a helper with a `switch` body).
        if (item.kind != ItemKind::Component &&
            !(item.kind == ItemKind::Helper && !item.body.empty())) {
            continue;
        }
        Scope scope;
        scope.bound.insert(item.props_name);
        for (const PropBinding& prop : item.props_bindings) {
            scope.bound.insert(prop.name);
        }
        for (const HelperParam& param : item.helper_params) {
            scope.bound.insert(param.name);
        }
        for (const Statement& statement : item.body) {
            scope.bound.insert(statement.names.begin(), statement.names.end());
        }
        for (Statement& statement : item.body) {
            if (!statement.init) {
                continue;
            }
            if (statement.kind == StatementKind::Expression) {
                this->statement(*statement.init, scope);
            } else {
                resolve(statement.init, scope);
            }
        }
        if (item.returned) {
            resolve_jsx(*item.returned, scope);
        }
        if (nodes_ > kWarnHelperAddedNodes && nodes_ <= kMaxHelperAddedNodes) {
            sink_.report(kSize, Severity::Warning,
                         "inlining helpers adds " + std::to_string(nodes_) +
                             " expression nodes to `" + item.name + "`",
                         item.name_span, "compute repeated values once in a `const`");
        }
    }
}

void expand_helpers(Module& module, DiagnosticSink& sink, CallSiteMap& call_sites) {
    HelperPass pass(module, sink, call_sites);
    pass.declare();
    pass.expand_module();
}

} // namespace internal

void import_helpers(Module& importer, const Module& declaring, std::string_view import_source) {
    for (const ModuleItem& item : importer.items) {
        if (item.kind != ItemKind::Import || item.side_effect || item.source != import_source) {
            continue;
        }
        for (const ImportName& name : item.names) {
            const auto found = declaring.helpers.find(name.name);
            if (!name.type_only && found != declaring.helpers.end() &&
                (!found->second || found->second->exported)) {
                importer.imported_helpers.insert_or_assign(std::string(name.local()),
                                                           found->second);
            }
        }
    }
}

} // namespace tessera::compiler::jsx
