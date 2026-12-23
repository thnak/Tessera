// SPDX-License-Identifier: MIT

// IR `message` expressions -> C++ (docs/design/message-format.md section 5): the `t("key", { name
// })` of the i18n shim. The read is one full-expression over the cached `LocaleService` pointer, so
// the argument views live until the formatted string has been built; a pointer that is still null
// (a build before mount) yields the visible key. The dependency on the locale epoch is the
// component's `epoch_changed` observable (`locale_epoch_observable`), which the read collector
// turns into the binding's dirty bit; a read inside an action has no such dependency.

#include "emit_expr.hpp"
#include "value_ops.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr std::string_view kLocaleType = "tessera::appfw::LocaleService";

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

} // namespace

std::string locale_epoch_observable(const ir::Component& component) {
    for (const ir::Observable& observable : component.observables) {
        if (observable.member != "epoch_changed") {
            continue;
        }
        const auto service =
            std::find_if(component.services.begin(), component.services.end(),
                         [&](const ir::Service& entry) { return entry.id == observable.service; });
        if (service != component.services.end() && service->type == kLocaleType) {
            return observable.id;
        }
    }
    return {};
}

ExprEmission emit_message(const ir::Expr& expr, const ir::Component& component,
                          const LocalBindings& locals, std::span<const ir::RecordType> records) {
    const auto service =
        std::find_if(component.services.begin(), component.services.end(),
                     [](const ir::Service& entry) { return entry.type == kLocaleType; });
    // The epoch observable is only a render read's dependency: a message in a handler or an
    // effect formats the locale at that moment and needs just the service (#1106).
    if (service == component.services.end()) {
        return fail("message `" + expr.id +
                    "` needs the component to bind `LocaleService` (the react-i18next shim "
                    "does this)");
    }
    std::string args;
    for (std::size_t i = 0; i < expr.fields.size(); ++i) {
        const ir::RecordField& field = expr.fields[i];
        if (!field.value) {
            return fail("argument `" + field.name + "` of message `" + expr.id + "` is missing");
        }
        const std::optional<TextValueType> type =
            infer_text_type(*field.value, component, records, locals);
        if (!type || *type == TextValueType::Bool) {
            return fail("argument `" + field.name + "` of message `" + expr.id +
                        "` is not an int, a float or a string");
        }
        ExprEmission emitted = emit_expr(*field.value, component, locals, records);
        if (!emitted.error.empty()) {
            return emitted;
        }
        std::string converted;
        switch (*type) {
        case TextValueType::Int:
            converted = "static_cast<std::int64_t>(" + emitted.text + ")";
            break;
        case TextValueType::Float:
            converted = "static_cast<double>(" + emitted.text + ")";
            break;
        default:
            converted = "std::string_view(" + emitted.text + ")";
            break;
        }
        args += (i == 0 ? "" : ", ") + std::string("{") + escape_string(field.name) + ", " +
                converted + "}";
    }
    return ExprEmission{"tessera::appfw::LocaleService::message(std::get<" + service->type +
                            "*>(services_), " + escape_string(expr.id) + ", {" + args + "})",
                        {}};
}

ExprEmission emit_template(const ir::Expr& expr, const ir::Component& component,
                           const LocalBindings& locals, std::span<const ir::RecordType> records) {
    bool substituted = false;
    for (const ir::TemplatePart& part : expr.parts) {
        substituted = substituted || part.expr != nullptr;
    }
    if (!substituted) {
        std::string folded;
        for (const ir::TemplatePart& part : expr.parts) {
            folded += part.text;
        }
        return ExprEmission{escape_string(folded), {}};
    }
    // A substituted template is one immediately invoked lambda that appends each part with the same
    // formatting the text bindings use, so `/note/${id}` in a handler argument and in a Text read
    // the same bytes (#1222). The result is a temporary std::string, which lives until the end of
    // the full expression that consumes it.
    CppWriter body;
    body.line("std::string tessera_text;");
    std::string error;
    if (!emit_value_ops(body, expr, component, records, locals, "", "tessera_text", error)) {
        return fail(error.empty() ? "a template substitution has no printable text form" : error);
    }
    body.line("return tessera_text;");
    std::string flat;
    for (const char c : body.text) {
        flat += c == '\n' ? ' ' : c;
    }
    return ExprEmission{"([&] { " + flat + "}())", {}};
}

} // namespace tessera::compiler::codegen::internal
