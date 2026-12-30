// SPDX-License-Identifier: MIT

#include "preview_tools.hpp"
#include "project_tools.hpp"
#include "query_tools.hpp"
#include "screenshot_tool.hpp"
#include "session_preview.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <system_error>

namespace tessera::mcp {
namespace {

// A finite number argument, given as a JSON number or as numeric text (the same rule as the
// in-memory path in `session.cpp`, kept beside the branch that needs it).
std::optional<float> number_value(const JsonValue* value) {
    if (value == nullptr) {
        return std::nullopt;
    }
    double parsed = 0.0;
    if (const std::optional<double> number = value->as_number(); number.has_value()) {
        parsed = *number;
    } else if (value->is_string() && !value->as_string()->empty() &&
               value->as_string()->size() <= 32) {
        const std::string_view text = *value->as_string();
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::nullopt;
        }
    } else {
        return std::nullopt;
    }
    if (!std::isfinite(parsed)) {
        return std::nullopt;
    }
    return static_cast<float>(parsed);
}

// A `uiId`: a decimal string (ids above 2^53 do not survive a JSON number, automation-ids-v1
// section 1) or a non-negative integer that does.
std::optional<std::uint64_t> ui_id_value(const JsonValue* value) {
    if (value == nullptr) {
        return std::nullopt;
    }
    if (const std::optional<std::int64_t> integer = value->as_integer();
        integer.has_value() && *integer >= 0) {
        return static_cast<std::uint64_t>(*integer);
    }
    if (!value->is_string() || value->as_string()->empty() || value->as_string()->size() > 20) {
        return std::nullopt;
    }
    const std::string_view text = *value->as_string();
    std::uint64_t parsed = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return parsed;
}

std::expected<std::uint64_t, RpcError> ui_id_argument(const JsonValue& arguments) {
    const std::optional<std::uint64_t> ui_id = ui_id_value(arguments.find("uiId"));
    if (!ui_id) {
        return std::unexpected(RpcError{RpcErrorCode::InvalidParams,
                                        "`uiId` must be a decimal string or a non-negative integer",
                                        kInvalidParamsCode});
    }
    return *ui_id;
}

} // namespace

std::optional<std::expected<ToolResult, RpcError>>
run_preview_project_call(SessionState& state, const JsonValue& arguments, std::string_view name) {
    if (name == "screenshot") {
        // Folder mode only: the renderer reads the project from disk.
        if (arguments.find("source") != nullptr) {
            return std::unexpected(RpcError{RpcErrorCode::InvalidParams,
                                            "`screenshot` renders the open project folder and "
                                            "takes no `source`",
                                            kInvalidParamsCode});
        }
        std::string_view stem = "screenshot";
        if (const JsonValue* value = arguments.find("name"); value != nullptr) {
            if (!value->is_string() || !is_screenshot_name(*value->as_string())) {
                return std::unexpected(RpcError{
                    RpcErrorCode::InvalidParams,
                    "`name` must be 1 to 64 letters, digits, `_` or `-`", kInvalidParamsCode});
            }
            stem = *value->as_string();
        }
        return std::expected<ToolResult, RpcError>(run_screenshot_tool(state, stem));
    }
    const bool preview_tool = name == "snapshot" || name == "query_style" || name == "pick";
    if (!preview_tool || arguments.find("source") != nullptr) {
        return std::nullopt;
    }
    auto loaded = load_open_project(state);
    if (!loaded) {
        return std::expected<ToolResult, RpcError>(loaded.error());
    }
    if (name == "snapshot") {
        return std::expected<ToolResult, RpcError>(
            run_snapshot_project_tool(state.viewport(), *loaded));
    }
    if (name == "query_style") {
        auto ui_id = ui_id_argument(arguments);
        if (!ui_id) {
            return std::unexpected(ui_id.error());
        }
        return std::expected<ToolResult, RpcError>(
            run_query_style_project_tool(state.viewport(), *loaded, *ui_id));
    }
    const std::optional<float> x = number_value(arguments.find("x"));
    const std::optional<float> y = number_value(arguments.find("y"));
    if (!x || !y) {
        return std::unexpected(RpcError{RpcErrorCode::InvalidParams,
                                        "`x` and `y` must be finite numbers", kInvalidParamsCode});
    }
    return std::expected<ToolResult, RpcError>(
        run_pick_project_tool(state.viewport(), *loaded, *x, *y));
}

} // namespace tessera::mcp
