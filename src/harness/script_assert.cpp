// SPDX-License-Identifier: MIT

#include "script_internal.hpp"

#include <charconv>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::harness::detail {
namespace {

const JsonValue* find_node(const JsonValue& snapshot, const ScriptStep& step) {
    const JsonValue* nodes = snapshot.find("nodes");
    const JsonValue::Array* list = nodes == nullptr ? nullptr : nodes->as_array();
    if (list == nullptr || !step.ui_id.has_value()) {
        return nullptr;
    }
    const std::string wanted = std::to_string(*step.ui_id);
    for (const JsonValue& node : *list) {
        const JsonValue* ui_id = node.find("uiId");
        const auto id = ui_id == nullptr ? std::nullopt : ui_id->as_string();
        if (!id.has_value() || *id != wanted) {
            continue;
        }
        if (step.item_key.has_value()) {
            const JsonValue* key = node.find("itemKey");
            const auto text = key == nullptr ? std::nullopt : key->as_string();
            if (!text.has_value() || *text != *step.item_key) {
                continue;
            }
        }
        return &node;
    }
    return nullptr;
}

std::optional<std::string> check_flag(const JsonValue& node, std::string_view key,
                                      const std::optional<bool>& expected) {
    if (!expected.has_value()) {
        return std::nullopt;
    }
    const JsonValue* member = node.find(key);
    const auto actual = member == nullptr ? std::nullopt : member->as_bool();
    if (actual == expected) {
        return std::nullopt;
    }
    return std::string(key) + " is " + (actual.value_or(false) ? "true" : "false") + ", expected " +
           (*expected ? "true" : "false");
}

const JsonValue* resolve_segments(const JsonValue& current, std::string_view path) {
    if (path.empty()) {
        return nullptr;
    }
    // The custom snapshot document carries the element's own names as exact flat keys (for
    // example `state.camera.yaw`), so try the whole remaining path first. If the path continues
    // past a flat key (`state.vec.1`), the longest dotted prefix that is a direct member of the
    // current object wins over walking one segment at a time.
    if (const JsonValue* exact = current.find(path); exact != nullptr) {
        return exact;
    }
    if (current.is_object()) {
        std::string_view::size_type dot = path.rfind('.');
        while (dot != std::string_view::npos && dot != 0) {
            if (const JsonValue* child = current.find(path.substr(0, dot)); child != nullptr) {
                return resolve_segments(*child, path.substr(dot + 1));
            }
            dot = dot == 0 ? std::string_view::npos : path.rfind('.', dot - 1);
        }
        const std::string_view::size_type first = path.find('.');
        if (first == std::string_view::npos || first == 0) {
            return nullptr;
        }
        const JsonValue* child = current.find(path.substr(0, first));
        return child == nullptr ? nullptr : resolve_segments(*child, path.substr(first + 1));
    }
    if (const JsonValue::Array* array = current.as_array(); array != nullptr) {
        const std::string_view::size_type dot = path.find('.');
        const std::string_view segment = dot == std::string_view::npos ? path : path.substr(0, dot);
        std::size_t index = 0;
        const char* first = segment.data();
        const char* last = first + segment.size();
        const auto parsed = std::from_chars(first, last, index);
        if (parsed.ec != std::errc{} || parsed.ptr != last || index >= array->size()) {
            return nullptr;
        }
        const JsonValue& element = (*array)[index];
        return dot == std::string_view::npos ? &element
                                             : resolve_segments(element, path.substr(dot + 1));
    }
    return nullptr;
}

const JsonValue* resolve_path(const JsonValue& root, std::string_view path) {
    return resolve_segments(root, path);
}

bool custom_values_equal(const JsonValue& actual, const JsonValue& expected) {
    const auto actual_number = actual.as_number();
    const auto expected_number = expected.as_number();
    if (actual_number.has_value() && expected_number.has_value()) {
        return *actual_number == *expected_number;
    }
    return actual == expected;
}

std::optional<std::string> check_text(const JsonValue& node, std::string_view key,
                                      const std::optional<std::string>& expected) {
    if (!expected.has_value()) {
        return std::nullopt;
    }
    const JsonValue* member = node.find(key);
    const auto actual = member == nullptr ? std::nullopt : member->as_string();
    if (actual.has_value() && *actual == *expected) {
        return std::nullopt;
    }
    return std::string(key) + " is \"" + std::string(actual.value_or("")) + "\", expected \"" +
           *expected + "\"";
}

} // namespace

std::optional<std::string> evaluate_assertion(const ScriptStep& step, const JsonValue& snapshot) {
    const JsonValue* node = find_node(snapshot, step);
    if (node == nullptr) {
        // `exists: false` is the only expectation an absent node satisfies.
        if (step.expect_exists == false) {
            return std::nullopt;
        }
        return std::string("node not found");
    }
    if (step.expect_exists == false) {
        return std::string("node exists, expected it to be absent");
    }
    for (const auto& failure : {check_flag(*node, "visible", step.expect_visible),
                                check_flag(*node, "enabled", step.expect_enabled),
                                check_flag(*node, "focused", step.expect_focused),
                                check_flag(*node, "selected", step.expect_selected),
                                check_text(*node, "text", step.expect_text),
                                check_text(*node, "name", step.expect_name)}) {
        if (failure.has_value()) {
            return failure;
        }
    }
    return std::nullopt;
}

std::optional<std::string> evaluate_custom_assertion(const ScriptStep& step,
                                                     const JsonValue& snapshot) {
    if (!step.equals.has_value()) {
        return std::string("assertCustom step has no expected value");
    }
    const JsonValue* actual = resolve_path(snapshot, step.path);
    if (actual == nullptr) {
        return "path \"" + step.path + "\" was not found in the custom snapshot";
    }
    if (custom_values_equal(*actual, *step.equals)) {
        return std::nullopt;
    }
    return "path \"" + step.path + "\" did not equal the expected value";
}

} // namespace tessera::harness::detail
