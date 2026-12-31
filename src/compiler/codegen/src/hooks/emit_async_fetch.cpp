// SPDX-License-Identifier: MIT

// The generated form of one `fetch` step (ADR-075, issue #1525). The request, the decoding and
// every failure rule are in the SDK (`tessera/appfw/fetch_host.hpp`); the code here only fills in
// this call site's values.

#include "emit_async_fetch.hpp"
#include "emit_async_join.hpp"
#include "emit_payload_locals.hpp"
#include "expr/emit_expr.hpp"

#include <optional>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

std::string http_method_case(std::string_view method) {
    std::string name(method.substr(0, 1));
    for (const char c : method.substr(1)) {
        name.push_back(static_cast<char>(c - 'A' + 'a'));
    }
    return name;
}

// The C++ spelling of a decoded type: scalars, records, `list<>` and `optional<>`.
std::optional<std::string> decoded_type(std::string_view type,
                                        std::span<const ir::RecordType> records) {
    for (const auto& [prefix, wrapper] :
         {std::pair<std::string_view, std::string_view>{"list<", "std::vector<"},
          std::pair<std::string_view, std::string_view>{"optional<", "std::optional<"}}) {
        if (type.starts_with(prefix) && type.ends_with('>')) {
            const std::optional<std::string> inner =
                decoded_type(type.substr(prefix.size(), type.size() - prefix.size() - 1), records);
            return inner ? std::optional<std::string>(std::string(wrapper) + *inner + ">")
                         : std::nullopt;
        }
    }
    for (const ir::RecordType& record : records) {
        if (record.name == type) {
            return record.name;
        }
    }
    return cpp_type(type);
}

} // namespace

namespace {

// The request of one `fetch` step as a `NetRequest` local named `request`.
bool emit_fetch_request(CppWriter& writer, const ir::Action& action, const std::string& request,
                        const ir::Component& component, std::span<const ir::Param> scope,
                        std::string& error) {
    const auto value = [&](const ir::Expr& expr, std::string& out) {
        const ExprEmission emitted = emit_expr(expr, component, payload_field_locals(scope));
        error = emitted.error;
        out = emitted.text;
        return emitted.error.empty();
    };
    writer.line("tessera::appfw::NetRequest " + request + ";");
    writer.line(request +
                ".method = tessera::appfw::HttpMethod::" + http_method_case(action.callee) + ";");
    const std::size_t parts = action.args.size() - action.headers.size();
    std::string text;
    for (std::size_t i = 0; i < parts; ++i) {
        if (!value(*action.args[i], text)) {
            return false;
        }
        writer.line(request + (i == 0 ? ".url = " : ".url += ") +
                    (i % 2 == 0 ? text : "tessera::appfw::url_part(" + text + ")") + ";");
    }
    for (std::size_t i = 0; i < action.headers.size(); ++i) {
        if (!value(*action.args[parts + i], text)) {
            return false;
        }
        writer.line(request + ".headers.emplace_back(" + escape_string(action.headers[i]) + ", " +
                    text + ");");
    }
    if (action.value) {
        if (!value(*action.value, text)) {
            return false;
        }
        writer.line(request + ".body = " + text + ";");
        writer.line(request + ".has_body = true;");
    }
    return true;
}

} // namespace

bool emit_fetch_child(CppWriter& writer, const ir::Action& action, int index,
                      const std::string& context, const ir::Component& component,
                      std::span<const ir::RecordType> records, std::span<const ir::Param> scope,
                      std::string& call, std::string& error) {
    const std::string request = "tessera_request_" + std::to_string(index);
    if (!emit_fetch_request(writer, action, request, component, scope, error)) {
        return false;
    }
    const std::string arguments =
        "(tessera_fetch_host(), " + context + ", std::move(" + request + "))";
    if (action.item == "text") {
        call = "tessera::appfw::fetch_text" + arguments;
        return true;
    }
    const std::optional<std::string> type = decoded_type(action.result_type, records);
    if (!type) {
        error =
            "TESSERA_CODEGEN_UNSUPPORTED: `json<T>()` cannot decode `" + action.result_type + "`";
        return false;
    }
    call = "tessera::appfw::fetch_json<" + *type + ">" + arguments;
    return true;
}

bool emit_fetch_step(CppWriter& writer, const ir::Action& action, int index,
                     const ir::Component& component, std::span<const ir::RecordType> records,
                     std::vector<ir::Param>& scope, std::string& error) {
    const std::string tag = std::to_string(index);
    const std::string request = "tessera_request_" + tag;
    const std::string response = "tessera_response_" + tag;
    if (!emit_fetch_request(writer, action, request, component, scope, error)) {
        return false;
    }
    writer.line("auto " + response +
                " = co_await tessera_fetch_host().fetch(tessera_context, "
                "std::move(" +
                request + "));");
    std::string read;
    if (action.item == "text") {
        read = "tessera::appfw::response_text(std::move(" + response + "))";
    } else {
        const std::optional<std::string> type = decoded_type(action.result_type, records);
        if (!type) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: `json<T>()` cannot decode `" +
                    action.result_type + "`";
            return false;
        }
        read = "tessera::appfw::decode_response<" + *type + ">(" + response + ")";
    }
    if (action.result.empty()) {
        writer.line("(void)" + read + ";");
        return true;
    }
    writer.line(awaited_local(action.result_type, action.result, read));
    writer.line("(void)" + action.result + ";");
    scope.push_back(ir::Param{action.result, action.result_type});
    return true;
}

} // namespace tessera::compiler::codegen::internal
