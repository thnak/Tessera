// SPDX-License-Identifier: MIT

#include "session_companions.hpp"
#include "tool_session.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::mcp {
namespace {

std::string_view string_member(const JsonValue& object, std::string_view key) {
    const JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_string()) {
        return {};
    }
    return *value->as_string();
}

} // namespace

std::expected<std::vector<CompanionSource>, RpcError> parse_companion_files(const JsonValue& list) {
    std::vector<CompanionSource> companions;
    const JsonValue::Array* entries = list.as_array();
    std::size_t total = 0;
    if (entries == nullptr) {
        return std::unexpected(RpcError{RpcErrorCode::InvalidParams,
                                        "`files` must be an array of {path, text}",
                                        kInvalidParamsCode});
    }
    for (const JsonValue& entry : *entries) {
        const std::string path = normalize_project_path(string_member(entry, "path"));
        const std::string_view text = string_member(entry, "text");
        if (!entry.is_object() || path.empty() || entry.find("text") == nullptr ||
            !entry.find("text")->is_string()) {
            return std::unexpected(
                RpcError{RpcErrorCode::InvalidParams,
                         "each `files` entry needs a project-relative `path` and a "
                         "`text` string",
                         kInvalidParamsCode});
        }
        total += text.size();
        if (text.size() > kMaxSourceBytes || total > kMaxSourceBytes) {
            return std::unexpected(RpcError{RpcErrorCode::InvalidParams,
                                            "`files` exceeds the 1 MiB input limit",
                                            kInputTooLargeCode});
        }
        companions.push_back(CompanionSource{path, std::string(text)});
    }
    return companions;
}

} // namespace tessera::mcp
