// SPDX-License-Identifier: MIT

// Issue #1612: validation of a `callContext` action (`nav(href)` / `ctx.navigate(href)`). Split
// from validate_actions.cpp to keep both translation units under the source-size limit.

#include "validate_internal.hpp"
#include "validate_record_detail.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::ir {
namespace {

using record_detail::find_declared_type;
using record_detail::find_member;
using record_detail::innermost_type;

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

} // namespace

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
