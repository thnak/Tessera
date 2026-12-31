// SPDX-License-Identifier: MIT

#include "emit_async_params.hpp"
#include "events/emit_events.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

// The `std::string_view` members of the payload records that have them.
struct ViewFields {
    std::string_view record;
    std::array<std::string_view, 2> fields;
};

constexpr std::array<ViewFields, 6> kViewFields{{
    {"TextChangeEvent", {"value", "target_value"}},
    {"TextSubmitEvent", {"value", "target_value"}},
    {"CompositionEvent", {"text", ""}},
    {"AnimationEvent", {"name", ""}},
    {"TransitionEvent", {"name", ""}},
    {"ErrorInfo", {"code", "message"}},
}};

// `const T&` as the value type `T`.
std::string value_type(std::string_view type) {
    if (type.starts_with("const ")) {
        type.remove_prefix(6);
    }
    if (type.ends_with('&')) {
        type.remove_suffix(1);
    }
    return std::string(type);
}

} // namespace

std::optional<AsyncRunParams> async_run_params(const ir::Handler& handler,
                                               const HandlerCaptureTable& captures,
                                               std::span<const ir::RecordType> records) {
    const std::optional<PayloadParams> params = handler_params(handler, captures, records);
    if (!params) {
        return std::nullopt;
    }
    // A handler with no parameter still has the unnamed `event` of its signature; the run has no
    // use for it.
    const std::size_t count = params->names.size() - (handler.params.empty() ? 1U : 0U);
    const std::size_t first_own = count - handler.params.size();
    AsyncRunParams out;
    for (std::size_t i = 0; i < count; ++i) {
        const std::string& name = params->names[i];
        out.decl += ", " + value_type(params->each_type[i]) + " " + name;
        out.args += ", " + name;
        out.prologue.push_back("(void)" + name + ";");
    }
    for (std::size_t i = 0; i < handler.params.size(); ++i) {
        // Not `auto*`: a std::array iterator is a class type outside libstdc++.
        const auto view =
            std::ranges::find(kViewFields, handler.params[i].type, &ViewFields::record);
        if (view == kViewFields.end()) {
            continue;
        }
        const std::string& name = params->names[first_own + i];
        for (const std::string_view field : view->fields) {
            if (field.empty()) {
                continue;
            }
            const std::string member = name + "." + std::string(field);
            const std::string own = "tessera_own_" + name + "_" + std::string(field);
            out.decl += ", std::string " + own;
            out.args += ", std::string(" + member + ")";
            out.prologue.push_back(member + " = " + own + ";");
        }
    }
    return out;
}

} // namespace tessera::compiler::codegen::internal
