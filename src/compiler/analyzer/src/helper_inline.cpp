// SPDX-License-Identifier: MIT

// Expression rewriting of the pure-helper expansion (ADR-128): resolve the names of one expression
// and replace each helper call by the helper's normalized body with the arguments substituted.

#include "helper_expansion_internal.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::jsx::internal {
namespace {

constexpr std::string_view kCall = "TESSERA_REACT_HELPER_CALL";
constexpr std::string_view kImpure = "TESSERA_REACT_HELPER_IMPURE";
constexpr std::string_view kForm = "TESSERA_REACT_HELPER_FORM";
constexpr std::string_view kSize = "TESSERA_REACT_HELPER_SIZE";
constexpr std::string_view kHatch =
    "keep the helper pure, or move the logic to a `// Note: bind::<id>` handler of the developer "
    "class";

// The calls ir-v1-expr.md section 4.2 names, the numeric conversions and the two builders.
bool is_pure_builtin(std::string_view name) {
    constexpr std::string_view kNames[] = {
        "min",     "max",      "clamp",    "abs",          "floor",   "ceil",       "round",
        "toInt",   "toFloat",  "length",   "formatNumber", "compare", "parseIntOr", "parseFloatOr",
        "int",     "float",    "double",   "int8_t",       "int16_t", "int32_t",    "int64_t",
        "uint8_t", "uint16_t", "uint32_t", "uint64_t",     "Set",     "Map",        "Number",
        "String",  "Boolean",  "hexToHsv", "hsvToHex",     "qrPath"};
    return std::ranges::find(kNames, name) != std::end(kNames);
}

bool is_mutating_method(std::string_view name) {
    constexpr std::string_view kNames[] = {"push",   "pop", "shift", "unshift", "splice",    "set",
                                           "delete", "add", "clear", "fill",    "copyWithin"};
    return std::ranges::find(kNames, name) != std::end(kNames);
}

bool is_assignment(std::string_view op) {
    constexpr std::string_view kOps[] = {
        "=",  "+=",  "-=",  "*=",   "/=",  "%=",  "**=", "&=", "|=",
        "^=", "<<=", ">>=", "?\?=", "||=", "&&=", "++",  "--", "await"};
    return std::ranges::find(kOps, op) != std::end(kOps);
}

} // namespace

bool HelperPass::is_helper_name(const std::string& name) const {
    return sources_.contains(name) || module_.imported_helpers.contains(name);
}

void HelperPass::report(std::string_view code, std::string message, Span span,
                        std::string suggestion) {
    failed_ = true;
    sink_.error(code, std::move(message), span, std::move(suggestion));
}

bool HelperPass::charge(std::size_t nodes, Span span) {
    nodes_ += nodes;
    if (nodes_ <= kMaxHelperAddedNodes) {
        return true;
    }
    if (!failed_) {
        report(kSize,
               "inlining helpers here adds more than " + std::to_string(kMaxHelperAddedNodes) +
                   " expression nodes",
               span, "compute the value once in a `const` and reuse it, or split the component");
    }
    return false;
}

void HelperPass::resolve_call(ExprPtr& slot, Scope& scope) {
    Expr& call = *slot;
    Expr& callee = *call.operands[0];
    const auto arguments = [&](bool arrows) {
        for (std::size_t i = 1; i < call.operands.size(); ++i) {
            if (!call.operands[i]) {
                continue;
            }
            if (scope.closed && !arrows && call.operands[i]->kind == ExprKind::Arrow) {
                report(kImpure, "a helper body cannot create a function value",
                       call.operands[i]->span, std::string(kHatch));
                continue;
            }
            resolve(call.operands[i], scope);
        }
    };
    if (callee.kind == ExprKind::Member || callee.kind == ExprKind::OptionalMember) {
        if (scope.closed && is_mutating_method(callee.text)) {
            report(kImpure, "`." + callee.text + "` mutates its receiver", callee.span,
                   std::string(kHatch));
            return;
        }
        for (ExprPtr& object : callee.operands) {
            const bool global = object && object->kind == ExprKind::Identifier &&
                                (object->text == "Math" || object->text == "Array" ||
                                 object->text == "Object" || object->text == "Number") &&
                                !scope.bound.contains(object->text);
            if (object && !global) {
                resolve(object, scope);
            }
        }
        arguments(true);
        return;
    }
    if (callee.kind != ExprKind::Identifier || scope.bound.contains(callee.text) ||
        scope.locals.contains(callee.text)) {
        if (scope.closed) {
            report(kImpure, "a helper body calls only pure functions and other helpers",
                   callee.span, std::string(kHatch));
        }
        arguments(true);
        return;
    }
    const std::string name = callee.text;
    if (untyped_.contains(name)) {
        report(kForm, "`" + name + "` is called, so it needs typed parameters and a return type",
               callee.span, "write `const " + name + " = (value: int): string => ...`");
        return;
    }
    if (!is_helper_name(name)) {
        if (scope.closed && !is_pure_builtin(name)) {
            if (name.starts_with("use")) {
                report(kImpure, "a helper cannot call the hook `" + name + "`", callee.span,
                       "write a `function use...` custom hook instead");
            } else if (!imported_names_.contains(name)) {
                report(kCall, "`" + name + "` is neither an allowlisted function nor a pure helper",
                       callee.span, "call an allowlisted function or another helper");
            } else {
                failed_ = true; // the import is reported where it does not resolve
            }
        }
        arguments(false);
        return;
    }
    std::vector<ExprPtr> passed;
    bool complete = true;
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        if (call.operands[i]) {
            resolve(call.operands[i], scope);
        }
        complete = complete && call.operands[i] != nullptr;
    }
    std::shared_ptr<const HelperTemplate> helper;
    const auto imported = module_.imported_helpers.find(name);
    const bool cross_file = imported != module_.imported_helpers.end();
    if (cross_file) {
        helper = imported->second;
    } else {
        helper = normalize(name, callee.span);
    }
    if (helper == nullptr || !complete) {
        failed_ = true; // already reported at the declaration
        return;
    }
    if (call.operands.size() - 1 != helper->params.size() || !call.type_args.empty()) {
        report(kCall,
               "`" + name + "` takes " + std::to_string(helper->params.size()) +
                   " argument(s), but the call passes " + std::to_string(call.operands.size() - 1),
               call.span, "pass every parameter");
        return;
    }
    if (scope.closed) {
        depth_ = std::max(depth_, helper->depth + 1);
        if (depth_ > kMaxHelperDepth) {
            report(kSize,
                   "helper calls nest deeper than " + std::to_string(kMaxHelperDepth) + " levels",
                   call.span, "merge some of the helpers");
            return;
        }
    }
    for (std::size_t i = 1; i < call.operands.size(); ++i) {
        passed.push_back(std::move(call.operands[i]));
    }
    const Span site = call.span;
    ExprPtr body = instantiate(*helper, std::move(passed), site, cross_file);
    if (!body) {
        slot = std::make_unique<Expr>();
        slot->span = site;
        return;
    }
    if (!cross_file && !scope.closed) {
        const auto source = sources_.find(name);
        if (source != sources_.end()) {
            call_sites_.regions.push_back(ExpandedRegion{source->second.item->span, site, name});
        }
    }
    slot = std::move(body);
}

void HelperPass::resolve_identifier(ExprPtr& slot, Scope& scope) {
    const std::string name = slot->text;
    if (const auto local = scope.locals.find(name); local != scope.locals.end()) {
        const Span span = slot->span;
        Expr& value = const_cast<Expr&>(*local->second);
        if (!charge(measure(value), span)) {
            return;
        }
        slot = clone_expr(value);
        return;
    }
    if (scope.bound.contains(name)) {
        return;
    }
    if (is_helper_name(name)) {
        report(kCall, "helper `" + name + "` is not a value; it can only be called", slot->span,
               "write `(x) => " + name + "(x)` where a callback is accepted");
        return;
    }
    if (!scope.closed || name == "undefined") {
        return;
    }
    const auto constant = constants_.find(name);
    if (constant == constants_.end()) {
        if (imported_names_.contains(name)) {
            report(kImpure,
                   "a helper reads only its parameters, its locals and constants of its own file; "
                   "`" +
                       name + "` is imported",
                   slot->span, "pass it as a parameter or declare the constant in this file");
        } else {
            report(kImpure, "`" + name + "` is not a parameter, a local or a constant of this file",
                   slot->span, "pass it as a parameter");
        }
        return;
    }
    if (std::ranges::find(inlining_constants_, name) != inlining_constants_.end() ||
        inlining_constants_.size() >= kMaxHelperDepth) {
        report(kSize, "constant `" + name + "` cannot be inlined into the helper", slot->span);
        return;
    }
    const Span span = slot->span;
    ExprPtr value = clone_expr(*constant->second);
    if (!charge(measure(*value), span)) {
        return;
    }
    move_to(*value, span);
    inlining_constants_.push_back(name);
    resolve(value, scope);
    inlining_constants_.pop_back();
    slot = std::move(value);
}

void HelperPass::resolve(ExprPtr& slot, Scope& scope) {
    Expr& expr = *slot;
    switch (expr.kind) {
    case ExprKind::Identifier:
        resolve_identifier(slot, scope);
        return;
    case ExprKind::Call:
        if (!expr.operands.empty() && expr.operands[0]) {
            resolve_call(slot, scope);
            return;
        }
        break;
    case ExprKind::Member:
        // `PRICES.usd` of a constant object literal is the field, which has an IR form where the
        // object itself has none.
        if (scope.closed && expr.operands.size() == 1 && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier &&
            !scope.bound.contains(expr.operands[0]->text) &&
            !scope.locals.contains(expr.operands[0]->text)) {
            const auto found = constants_.find(expr.operands[0]->text);
            if (found != constants_.end() && found->second->kind == ExprKind::Object &&
                !found->second->spread_base) {
                for (const ObjectProperty& property : found->second->properties) {
                    if (property.key == expr.text && property.value) {
                        const Span span = expr.span;
                        slot = clone_expr(*property.value);
                        move_to(*slot, span);
                        resolve(slot, scope);
                        return;
                    }
                }
            }
        }
        break;
    case ExprKind::Binary:
    case ExprKind::Unary:
        if (scope.closed && is_assignment(expr.text)) {
            report(kImpure, "`" + expr.text + "` is not pure", expr.span, std::string(kHatch));
            return;
        }
        break;
    case ExprKind::Arrow: {
        Scope inner = scope;
        for (const std::string& param : expr.params) {
            inner.bound.insert(param);
            inner.locals.erase(param);
        }
        if (expr.arrow_block_body) {
            for (ExprPtr& child : expr.operands) {
                if (child) {
                    statement(*child, inner);
                }
            }
        } else {
            for (ExprPtr& child : expr.operands) {
                if (child) {
                    resolve(child, inner);
                }
            }
        }
        return;
    }
    case ExprKind::Jsx:
        if (scope.closed) {
            report(kForm, "a helper returns a value, not an element", expr.span,
                   "declare a component with an uppercase name");
        } else if (expr.jsx) {
            resolve_jsx(*expr.jsx, scope);
        }
        return;
    case ExprKind::Block:
    case ExprKind::If:
    case ExprKind::Const:
    case ExprKind::Return:
    case ExprKind::Switch:
    case ExprKind::ForOf:
    case ExprKind::Try:
        statement(expr, scope);
        return;
    default:
        break;
    }
    for_children(expr, [&](ExprPtr& child) { resolve(child, scope); });
}

// A statement of a handler or effect body. A helper call is a value, so a call whose result is
// dropped is rejected rather than silently removed.
void HelperPass::statement(Expr& expr, Scope& scope) {
    switch (expr.kind) {
    case ExprKind::Block: {
        Scope inner = scope;
        for (ExprPtr& child : expr.operands) {
            if (child) {
                statement(*child, inner);
                if (child->kind == ExprKind::Const) {
                    inner.bound.insert(child->text);
                    inner.bound.insert(child->array_pattern.begin(), child->array_pattern.end());
                    scope.bound.insert(child->text);
                }
            }
        }
        return;
    }
    case ExprKind::If:
    case ExprKind::Switch:
    case ExprKind::Try:
        for (ExprPtr& child : expr.operands) {
            if (!child) {
                continue;
            }
            if (child->kind == ExprKind::Block) {
                statement(*child, scope);
            } else {
                resolve(child, scope);
            }
        }
        return;
    case ExprKind::ForOf:
        if (expr.operands.size() == 2 && expr.operands[0] && expr.operands[1]) {
            resolve(expr.operands[0], scope);
            Scope inner = scope;
            inner.bound.insert(expr.text);
            statement(*expr.operands[1], inner);
        }
        return;
    case ExprKind::Const:
    case ExprKind::Return:
        for (ExprPtr& child : expr.operands) {
            if (child) {
                resolve(child, scope);
            }
        }
        if (expr.kind == ExprKind::Const) {
            scope.bound.insert(expr.text);
        }
        return;
    case ExprKind::Call:
        if (!expr.operands.empty() && expr.operands[0] &&
            expr.operands[0]->kind == ExprKind::Identifier &&
            !scope.bound.contains(expr.operands[0]->text) &&
            is_helper_name(expr.operands[0]->text)) {
            report(kCall,
                   "the result of helper `" + expr.operands[0]->text +
                       "` is unused; a helper has no effect to run",
                   expr.span, "pass the call to a setter, or remove it");
            return;
        }
        [[fallthrough]];
    default:
        for_children(expr, [&](ExprPtr& child) { resolve(child, scope); });
        return;
    }
}

void HelperPass::resolve_jsx(JsxNode& node, Scope& scope) {
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            resolve(attribute.expr, scope);
        }
    }
    if (node.expr) {
        resolve(node.expr, scope);
    }
    for (JsxPtr& child : node.children) {
        if (child) {
            resolve_jsx(*child, scope);
        }
    }
}

} // namespace tessera::compiler::jsx::internal
