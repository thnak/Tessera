// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_navlink.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";

ExprPtr path_read(const Span& span) {
    return make_identifier(std::string(kNavPath), span);
}

ExprPtr equals_path(const std::string& to, const Span& span) {
    std::vector<ExprPtr> operands;
    operands.push_back(path_read(span));
    operands.push_back(make_string(to, span));
    return make_operator(ExprKind::Binary, "===", std::move(operands), span);
}

ExprPtr starts_with(const std::string& prefix, const Span& span) {
    auto call = std::make_unique<Expr>();
    call->kind = ExprKind::Call;
    call->span = span;
    call->operands.push_back(make_member(path_read(span), "startsWith", span));
    call->operands.push_back(make_string(prefix, span));
    call->height = call->operands[0]->height + 1;
    return call;
}

// `to` without a trailing slash, except the root itself.
std::string normalized(std::string to) {
    while (to.size() > 1 && to.back() == '/') {
        to.pop_back();
    }
    return to;
}

ExprPtr active_expression(const std::string& raw_to, bool end, const Span& span) {
    const std::string to = normalized(raw_to);
    if (to == "/" && !end) {
        return starts_with("/", span);
    }
    if (end || to == "/") {
        return equals_path(to, span);
    }
    std::vector<ExprPtr> operands;
    operands.push_back(equals_path(to, span));
    operands.push_back(starts_with(to + "/", span));
    return make_operator(ExprKind::Binary, "||", std::move(operands), span);
}

ExprPtr conditional(ExprPtr test, ExprPtr then_value, ExprPtr else_value, const Span& span) {
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(test));
    operands.push_back(std::move(then_value));
    operands.push_back(std::move(else_value));
    return make_operator(ExprKind::Conditional, "", std::move(operands), span);
}

// Replaces every `<param>.isActive` in `expr` with the active expression. Any other read of the
// parameter has no equivalent: the shim computes the one member react-router calls `isActive`.
bool substitute(ExprPtr& expr, const std::string& param, const std::vector<std::string>& locals,
                const std::string& to, bool end, DiagnosticSink& sink) {
    if (!expr) {
        return true;
    }
    if (expr->kind == ExprKind::Member && expr->operands.size() == 1 && expr->operands[0] &&
        expr->operands[0]->kind == ExprKind::Identifier && expr->operands[0]->text == param) {
        if (expr->text != "isActive") {
            sink.error(kForm, "`" + expr->text + "` of the NavLink state has no equivalent",
                       expr->span, "only `isActive` is computed; pending state has no route read");
            return false;
        }
        expr = active_expression(to, end, expr->span);
        return true;
    }
    if (expr->kind == ExprKind::Identifier &&
        std::ranges::find(locals, expr->text) != locals.end()) {
        expr = active_expression(to, end, expr->span); // `({ isActive }) =>`
        return true;
    }
    if (expr->kind == ExprKind::Identifier && expr->text == param) {
        sink.error(kForm, "the NavLink state is read only as `" + param + ".isActive`", expr->span,
                   "write `(state) => state.isActive ? \"on\" : \"off\"`");
        return false;
    }
    bool ok = true;
    for (ExprPtr& operand : expr->operands) {
        ok = substitute(operand, param, locals, to, end, sink) && ok;
    }
    for (ObjectProperty& property : expr->properties) {
        ok = substitute(property.value, param, locals, to, end, sink) && ok;
    }
    return ok;
}

bool is_string(const JsxAttribute& attribute) {
    return attribute.kind == JsxAttrKind::String ||
           (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
            attribute.expr->kind == ExprKind::String);
}

std::string string_of(const JsxAttribute& attribute) {
    return attribute.kind == JsxAttrKind::String ? attribute.string_value : attribute.expr->text;
}

} // namespace

bool rewrite_navlink_state(JsxNode& node, DiagnosticSink& sink, const std::string& to) {
    bool end = false;
    JsxAttribute* class_name = nullptr;
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.name == "end") {
            const bool literal = attribute.kind == JsxAttrKind::Flag ||
                                 (attribute.kind == JsxAttrKind::Expression && attribute.expr &&
                                  attribute.expr->kind == ExprKind::Boolean);
            if (!literal) {
                sink.error(kForm, "`end` of `NavLink` is a boolean literal", attribute.span,
                           "write `end` or `end={false}`");
                return false;
            }
            end = attribute.kind == JsxAttrKind::Flag || attribute.expr->boolean;
        } else if (attribute.name == "className") {
            class_name = &attribute;
        } else if (attribute.name == "style" && attribute.kind == JsxAttrKind::Expression &&
                   attribute.expr && attribute.expr->kind == ExprKind::Arrow) {
            sink.error(kForm, "a function `style` of `NavLink` has no equivalent", attribute.span,
                       "switch a className on `isActive` and style by class");
            return false;
        }
    }
    const Span span = node.tag_span;
    ExprPtr value;
    if (class_name != nullptr && class_name->kind == JsxAttrKind::Expression && class_name->expr &&
        class_name->expr->kind == ExprKind::Arrow) {
        Expr& arrow = *class_name->expr;
        if (arrow.arrow_block_body || arrow.operands.size() != 1 || arrow.params.size() > 1) {
            sink.error(kForm, "a function `className` of `NavLink` is one expression", arrow.span,
                       "write `(state) => state.isActive ? \"on\" : \"off\"`");
            return false;
        }
        ExprPtr body = std::move(arrow.operands[0]);
        std::vector<std::string> locals;
        for (const ParamBinding& binding : arrow.param_pattern) {
            if (binding.key != "isActive") {
                sink.error(kForm, "`" + binding.key + "` of the NavLink state has no equivalent",
                           arrow.span, "only `isActive` is computed; pending state has no route read");
                arrow.operands[0] = std::move(body);
                return false;
            }
            locals.push_back(binding.local);
        }
        const std::string param =
            arrow.params.empty() || !arrow.param_pattern.empty() ? std::string() : arrow.params[0];
        if (!substitute(body, param, locals, to, end, sink)) {
            arrow.operands[0] = std::move(body); // the element stays as written
            return false;
        }
        value = std::move(body);
    } else if (class_name == nullptr || is_string(*class_name)) {
        const std::string base = class_name == nullptr ? std::string() : string_of(*class_name);
        const std::string active = base.empty() ? "active" : base + " active";
        value = conditional(active_expression(to, end, span), make_string(active, span),
                            make_string(base, span), span);
    } else {
        sink.error(kForm, "`className` of `NavLink` is a string or a function of the state",
                   class_name->span, "write className=\"nav\" or (state) => ...");
        return false;
    }
    std::erase_if(node.attributes, [](const JsxAttribute& a) { return a.name == "end"; });
    // react-router marks the active link `aria-current="page"`; an explicit one wins.
    const bool has_current = std::ranges::any_of(
        node.attributes, [](const JsxAttribute& a) { return a.name == "aria-current"; });
    if (!has_current) {
        JsxAttribute current;
        current.name = "aria-current";
        current.kind = JsxAttrKind::Expression;
        current.expr = conditional(active_expression(to, end, span), make_string("page", span),
                                   make_string("false", span), span);
        current.span = span;
        current.name_span = span;
        node.attributes.push_back(std::move(current));
    }
    const auto existing = std::ranges::find_if(
        node.attributes, [](const JsxAttribute& a) { return a.name == "className"; });
    if (existing != node.attributes.end()) {
        existing->kind = JsxAttrKind::Expression;
        existing->string_value.clear();
        existing->expr = std::move(value);
    } else {
        JsxAttribute attribute;
        attribute.name = "className";
        attribute.kind = JsxAttrKind::Expression;
        attribute.expr = std::move(value);
        attribute.span = span;
        attribute.name_span = span;
        node.attributes.push_back(std::move(attribute));
    }
    return true;
}

std::vector<Statement> navlink_bindings(const Span& span) {
    std::vector<Statement> bindings;
    bindings.push_back(make_router_service_binding(std::string(kNavService), span));
    bindings.push_back(
        make_observable_read(std::string(kNavPath), std::string(kNavService), "pathname", span));
    return bindings;
}

} // namespace tessera::compiler::jsx::shim
