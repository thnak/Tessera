// SPDX-License-Identifier: MIT
//
// Custom-element headless commands (docs/specs/custom-elements-v1.md section 11.5): `custom` and
// `customSnapshot` argument codec. Split from command.cpp at the source-size limit; shared field
// rules come from command_internal.hpp.

#include "command_internal.hpp"

#include <expected>
#include <string>
#include <utility>

namespace tessera::harness::detail {

std::expected<CommandPayload, ProtocolError> decode_custom_command(const JsonValue& arguments) {
    if (auto error = reject_unknown(arguments, {"uiId", "command", "args"}); error.has_value()) {
        return std::unexpected(std::move(*error));
    }
    CustomCommand command;
    const JsonValue* ui_id = arguments.find("uiId");
    if (ui_id == nullptr) {
        return invalid_argument("uiId is required", "uiId");
    }
    if (!read_ui_id(*ui_id, command.ui_id)) {
        return invalid_argument("uiId must be an unsigned decimal string", "uiId");
    }
    const JsonValue* name = arguments.find("command");
    auto text = read_string(name);
    if (name == nullptr) {
        return invalid_argument("command is required for custom", "command");
    }
    if (!text.has_value()) {
        return invalid_argument("command must be a string", "command");
    }
    if (text->empty()) {
        return invalid_argument("command must not be empty", "command");
    }
    command.command = std::move(*text);
    if (const JsonValue* args = arguments.find("args"); args != nullptr) {
        if (!args->is_object()) {
            return invalid_argument("args must be an object", "args");
        }
        command.args = *args;
    }
    return CommandPayload{std::move(command)};
}

std::expected<CommandPayload, ProtocolError>
decode_custom_snapshot_command(const JsonValue& arguments) {
    if (auto error = reject_unknown(arguments, {"uiId"}); error.has_value()) {
        return std::unexpected(std::move(*error));
    }
    CustomSnapshotCommand command;
    const JsonValue* ui_id = arguments.find("uiId");
    if (ui_id == nullptr) {
        return invalid_argument("uiId is required", "uiId");
    }
    if (!read_ui_id(*ui_id, command.ui_id)) {
        return invalid_argument("uiId must be an unsigned decimal string", "uiId");
    }
    return CommandPayload{command};
}

std::expected<JsonValue, ProtocolError> encode_custom_command(const CustomCommand& command) {
    if (command.command.empty()) {
        return invalid_argument("command must not be empty", "command");
    }
    if (!command.args.is_object()) {
        return invalid_argument("args must be an object", "args");
    }
    JsonValue::Object members;
    members.emplace_back("uiId", JsonValue::string(std::to_string(command.ui_id)));
    members.emplace_back("command", JsonValue::string(command.command));
    if (!command.args.empty()) {
        members.emplace_back("args", command.args);
    }
    return JsonValue::object(std::move(members));
}

std::expected<JsonValue, ProtocolError>
encode_custom_snapshot_command(const CustomSnapshotCommand& command) {
    JsonValue::Object members;
    members.emplace_back("uiId", JsonValue::string(std::to_string(command.ui_id)));
    return JsonValue::object(std::move(members));
}

} // namespace tessera::harness::detail
