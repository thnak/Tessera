// SPDX-License-Identifier: MIT
//
// Custom-element headless protocol over the automation scene (spec
// docs/specs/custom-elements-v1.md section 11.5): `custom` routes a test command through the
// configured ElementSceneHost, and `customSnapshot` renders the element's snapshot as the JSON
// document `assertCustom` evaluates paths against. Split out of engine_host.cpp so the host's
// other command families stay separate translation units.

#include "tessera/automation/engine_host.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/element/scene/element_scene_host.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::automation {
namespace {

namespace harness = tessera::harness;
namespace ui = tessera::ui;

harness::ProtocolError error(harness::ProtocolErrorCode code, std::string message,
                             std::string detail = {}) {
    return harness::ProtocolError{code, std::move(message), std::move(detail), std::nullopt};
}

std::unexpected<harness::ProtocolError> unexpected(harness::ProtocolError value) {
    return std::unexpected(std::move(value));
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
                             text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

std::optional<std::int64_t> parse_integer(std::string_view text) {
    std::int64_t value = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto parsed = std::from_chars(first, last, value);
    if (parsed.ec != std::errc{} || parsed.ptr != last) {
        return std::nullopt;
    }
    return value;
}

std::optional<double> parse_number(std::string_view text) {
    double value = 0.0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto parsed = std::from_chars(first, last, value, std::chars_format::general);
    if (parsed.ec != std::errc{} || parsed.ptr != last || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

// Snapshot arrays render as `[a, b, c]` (snapshot_value_text). A path comparison sees them as
// JSON arrays of numbers so `equals: [1, 2]` matches naturally; non-numeric text stays a string.
std::optional<harness::JsonValue> parse_array(std::string_view text) {
    if (text.size() < 2 || text.front() != '[' || text.back() != ']') {
        return std::nullopt;
    }
    std::string_view inner = trim(text.substr(1, text.size() - 2));
    harness::JsonValue::Array values;
    if (inner.empty()) {
        return harness::JsonValue::array(std::move(values));
    }
    std::size_t start = 0;
    while (start <= inner.size()) {
        const std::size_t comma = inner.find(',', start);
        const std::string_view part =
            trim(comma == std::string_view::npos ? inner.substr(start)
                                                 : inner.substr(start, comma - start));
        const auto number = parse_number(part);
        if (!number.has_value()) {
            return std::nullopt;
        }
        values.push_back(harness::JsonValue::number(*number));
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return harness::JsonValue::array(std::move(values));
}

harness::JsonValue field_value(const element::SnapshotField& field) {
    const std::string_view kind = field.kind;
    if (kind == "bool") {
        if (field.text == "true") {
            return harness::JsonValue::boolean(true);
        }
        if (field.text == "false") {
            return harness::JsonValue::boolean(false);
        }
        return harness::JsonValue::string(field.text);
    }
    if (kind == "int") {
        if (const auto value = parse_integer(field.text); value.has_value()) {
            return harness::JsonValue::integer(*value);
        }
        return harness::JsonValue::string(field.text);
    }
    if (kind == "float") {
        if (const auto value = parse_number(field.text); value.has_value()) {
            return harness::JsonValue::number(*value);
        }
        return harness::JsonValue::string(field.text);
    }
    if (kind == "color" || kind == "vec2" || kind == "vec3" || kind == "vec4" || kind == "mat4") {
        if (auto array = parse_array(field.text); array.has_value()) {
            return std::move(*array);
        }
    }
    return harness::JsonValue::string(field.text);
}

harness::JsonValue serialize_snapshot(const element::CustomElementSnapshot& snapshot) {
    harness::JsonValue::Object members;
    members.emplace_back("element_id", harness::JsonValue::string(snapshot.element_id));
    members.emplace_back("lifecycle", harness::JsonValue::string(std::string(
                                          element::element_state_name(snapshot.state))));
    members.emplace_back("part_id", harness::JsonValue::integer(snapshot.part_id));
    members.emplace_back("error", harness::JsonValue::string(snapshot.error));
    members.emplace_back("last_event", harness::JsonValue::string(snapshot.last_event));
    for (const element::SnapshotField& field : snapshot.fields) {
        if (field.name.empty()) {
            continue;
        }
        const bool duplicate = [&members, &field] {
            for (const auto& member : members) {
                if (member.first == field.name) {
                    return true;
                }
            }
            return false;
        }();
        if (duplicate) {
            continue;
        }
        members.emplace_back(field.name, field_value(field));
    }
    return harness::JsonValue::object(std::move(members));
}

std::expected<element::TestArgs, harness::ProtocolError>
convert_args(const harness::JsonValue& args) {
    const harness::JsonValue::Object* object = args.as_object();
    if (object == nullptr) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "args must be a JSON object", "args"));
    }
    element::TestArgs converted;
    converted.reserve(object->size());
    for (const auto& [name, value] : *object) {
        if (const auto flag = value.as_bool(); flag.has_value()) {
            converted.emplace_back(name, element::PropertyValue::boolean(*flag));
        } else if (const auto integer = value.as_integer(); integer.has_value()) {
            converted.emplace_back(name, element::PropertyValue::integer(*integer));
        } else if (const auto number = value.as_number(); number.has_value()) {
            if (!std::isfinite(*number)) {
                return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                        "args value must be finite", name));
            }
            converted.emplace_back(name, element::PropertyValue::floating(*number));
        } else if (const auto text = value.as_string(); text.has_value()) {
            converted.emplace_back(name, element::PropertyValue::text(std::string(*text)));
        } else {
            return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                    "args only accepts bool, number, and string values", name));
        }
    }
    return converted;
}

harness::ProtocolError element_error(const ui::boundary::Error& value, std::string_view command) {
    if (value.code == "TESSERA_ELEMENT_TEST_HOOKS_DISABLED") {
        return error(harness::ProtocolErrorCode::InvalidArgument,
                     "custom test commands are compiled out of this build", std::string(command));
    }
    if (value.code == "TESSERA_ELEMENT_DISABLED") {
        return error(harness::ProtocolErrorCode::InvalidArgument,
                     "custom element is disabled after an earlier failure", value.message);
    }
    if (value.code == "TESSERA_ELEMENT_SCENE_NO_ELEMENT") {
        return error(harness::ProtocolErrorCode::InvalidArgument,
                     "target node does not host a custom element", std::string(command));
    }
    return error(harness::ProtocolErrorCode::Internal,
                 value.message.empty() ? value.code : value.message, value.code);
}

} // namespace

std::expected<bool, harness::ProtocolError>
EngineAutomationHost::dispatch_custom(const harness::CustomCommand& command) {
    ++stats_.custom_commands;
    if (config_.elements == nullptr) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "this host has no custom element host", command.command));
    }
    ui::Node* target = find_target(command.ui_id);
    if (target == nullptr) {
        return unexpected(error(harness::ProtocolErrorCode::UiIdNotFound,
                                "no visible node matches the automation id",
                                std::to_string(command.ui_id)));
    }
    if (!config_.elements->hosts(*target)) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "target node does not host a custom element",
                                std::to_string(command.ui_id)));
    }
    auto args = convert_args(command.args);
    if (!args.has_value()) {
        return std::unexpected(args.error());
    }
    auto handled = config_.elements->test_command(*target, command.command, *args);
    if (!handled.has_value()) {
        return unexpected(element_error(handled.error(), command.command));
    }
    record("automation.custom", diagnostics::TraceCategory::Frame);
    return *handled;
}

std::expected<harness::JsonValue, harness::ProtocolError>
EngineAutomationHost::custom_snapshot(const harness::CustomSnapshotCommand& command) {
    ++stats_.custom_snapshots;
    if (config_.elements == nullptr) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "this host has no custom element host", "customSnapshot"));
    }
    ui::Node* target = find_target(command.ui_id);
    if (target == nullptr) {
        return unexpected(error(harness::ProtocolErrorCode::UiIdNotFound,
                                "no visible node matches the automation id",
                                std::to_string(command.ui_id)));
    }
    if (!config_.elements->hosts(*target)) {
        return unexpected(error(harness::ProtocolErrorCode::InvalidArgument,
                                "target node does not host a custom element",
                                std::to_string(command.ui_id)));
    }
    record("automation.customSnapshot", diagnostics::TraceCategory::Frame);
    return serialize_snapshot(config_.elements->snapshot(*target));
}

} // namespace tessera::automation
