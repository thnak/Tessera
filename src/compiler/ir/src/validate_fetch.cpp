// SPDX-License-Identifier: MIT

// `Await` of method `fetch` (ADR-075, docs/specs/ir-v1.md section 2.1): the request line, the URL
// parts, the headers, the body and how the response body is read. Where it may appear and that its
// failure is routed are the rules of every awaited step (`validate_async_use`).

#include "validate_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace tessera::compiler::ir {

void validate_fetch(ValidationContext& context, const ComponentScope& scope, LocalNames& visible,
                    const Action& action, const SourceSpan& where) {
    if (action.target != "svc::tessera_fetch_host" || scope.ids.count(action.target) == 0) {
        context.report("TESSERA_IR_UNRESOLVED", "a `fetch` needs the fetch host requirement",
                       where);
    }
    static constexpr std::string_view kMethods[] = {"GET", "HEAD",  "POST",
                                                    "PUT", "PATCH", "DELETE"};
    if (std::ranges::find(kMethods, action.callee) == std::end(kMethods)) {
        context.report("TESSERA_IR_MALFORMED", "a `fetch` names an HTTP method", where);
    }
    // literal, substitution, ..., literal, then one value per header name.
    if (action.args.size() < action.headers.size() + 1 ||
        (action.args.size() - action.headers.size()) % 2 == 0) {
        context.report("TESSERA_IR_MALFORMED",
                       "a `fetch` carries the URL parts and one value per header", where);
    }
    for (const ExprPtr& arg : action.args) {
        require_expr(context, scope, visible, arg.get(), where, "a `fetch` URL part or header");
    }
    if (action.value) {
        if (action.callee == "GET" || action.callee == "HEAD") {
            context.report("TESSERA_IR_MALFORMED", "this `fetch` method carries no body", where);
        }
        require_expr(context, scope, visible, action.value.get(), where, "a `fetch` body");
    }
    if ((action.item != "json" && action.item != "text") || action.result_type.empty() ||
        !action.callback.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "a `fetch` reads its body as `json` or `text` with a type", where);
    }
    if (!action.result.empty()) {
        visible.push_back(action.result);
    }
}

} // namespace tessera::compiler::ir
