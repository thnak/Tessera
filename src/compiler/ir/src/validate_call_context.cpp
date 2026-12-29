// SPDX-License-Identifier: MIT

// Issue #1612: validation of a `callContext` action (`nav(href)` / `ctx.navigate(href)`). Split
// from validate_actions.cpp to keep both translation units under the source-size limit.

#include "validate_internal.hpp"
#include "validate_record_detail.hpp"

#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::compiler::ir {
namespace {

using record_detail::find_declared_type;
using record_detail::find_member;
using record_detail::innermost_type;

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

// A literal argument that can never have the parameter's type. References and computed values are
// typed by the C++ compiler, which refuses a narrowing brace initialization.
bool literal_refused(const Expr& value, std::string_view type) {
    if (value.kind != ExprKind::Literal) {
        return false;
    }
    if (type == "string") {
        return !std::holds_alternative<std::string>(value.literal);
    }
    if (type == "bool") {
        return !std::holds_alternative<bool>(value.literal);
    }
    const bool integer = std::holds_alternative<std::int64_t>(value.literal);
    return type == "int" ? !integer : !integer && !std::holds_alternative<double>(value.literal);
}

} // namespace

void validate_call_prop(ValidationContext& context, const ComponentScope& scope,
                        const LocalNames& visible, const Action& action, const SourceSpan& where) {
    const bool is_prop =
        starts_with(action.target, "prop::") && scope.props.count(action.target.substr(6)) != 0;
    if (!is_prop) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "action target `" + action.target + "` is not a callback prop", where);
        return;
    }
    const auto declared = scope.declared_types.find(action.target);
    const std::vector<std::string_view> params = declared != scope.declared_types.end()
                                                     ? callback_param_types(declared->second)
                                                     : std::vector<std::string_view>{};
    // ADR-162 item 2: one parameter is passed in `value`, two or more in `args`.
    const std::size_t wanted = params.size() > 1 ? params.size() : 0;
    if (action.args.size() != wanted || (wanted != 0 && action.value)) {
        context.report("TESSERA_IR_MALFORMED",
                       "`" + action.target + "` takes " +
                           (wanted != 0 ? std::to_string(wanted) + " arguments in `args`"
                                        : std::string("no `args`")),
                       where);
    }
    if (action.value) {
        require_expr(context, scope, visible, action.value.get(), where, "a callback argument");
    }
    for (std::size_t i = 0; i < action.args.size(); ++i) {
        require_expr(context, scope, visible, action.args[i].get(), where, "a callback argument");
        if (wanted == action.args.size() && action.args[i] &&
            literal_refused(*action.args[i], params[i])) {
            context.report("TESSERA_IR_MALFORMED",
                           "argument " + std::to_string(i + 1) + " of `" + action.target +
                               "` is not a `" + std::string(params[i]) + "`",
                           where);
        }
    }
}

void validate_call_context(ValidationContext& context, const ComponentScope& scope,
                           const LocalNames& visible, const Action& action,
                           const SourceSpan& where) {
    const std::string base = action.target.substr(0, action.target.find('.'));
    const auto declared = scope.declared_types.find(base);
    std::string handler_type;
    bool resolved = false;
    if (starts_with(action.target, "env::") && scope.ids.count(base) != 0 &&
        declared != scope.declared_types.end()) {
        const std::size_t dot = action.target.find('.');
        if (dot == std::string::npos) {
            handler_type = declared->second;
            resolved = is_handler_type(handler_type);
        } else if (const auto* record =
                       find_declared_type(context, innermost_type(declared->second))) {
            std::size_t index = 0;
            const std::string field = action.target.substr(dot + 1);
            if (const RecordMember* member = find_member(*record, field, index);
                member != nullptr && is_handler_type(member->type)) {
                handler_type = member->type;
                resolved = true;
            }
        }
    }
    if (!resolved) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "context handler target `" + action.target +
                           "` is not a handler-valued environment or record field",
                       where);
    } else if (action.value) {
        context.report("TESSERA_IR_MALFORMED",
                       "a `callContext` action carries its arguments, not a value", where);
    } else if (const std::optional<HandlerTypeInfo> parsed = parse_handler_type(handler_type);
               !parsed || action.args.size() != parsed->params.size()) {
        context.report("TESSERA_IR_MALFORMED",
                       "`" + action.target + "` takes " +
                           std::to_string(parsed ? parsed->params.size() : 0) +
                           " argument(s), not " + std::to_string(action.args.size()),
                       where);
    }
    for (const ExprPtr& arg : action.args) {
        require_expr(context, scope, visible, arg.get(), where, "a context handler argument");
    }
}

} // namespace tessera::compiler::ir
