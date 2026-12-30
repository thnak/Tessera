// SPDX-License-Identifier: MIT

#include "scene_persist.hpp"
#include "tessera/appfw/state_codec.hpp"

#include <cstdint>

namespace tessera::compiler::codegen::cli {

std::optional<eval::Value> decode_persisted(std::string_view type, bool json,
                                            std::string_view text) {
    if (!json) {
        return eval::Value::of_string(std::string(text));
    }
    if (type == "bool") {
        bool value = false;
        if (tessera::appfw::state_json_decode(text, value)) {
            return eval::Value::of_bool(value);
        }
    } else if (type == "int") {
        std::int32_t value = 0;
        if (tessera::appfw::state_json_decode(text, value)) {
            return eval::Value::of_int(value);
        }
    } else if (type == "float" || type == "length") {
        double value = 0.0;
        if (tessera::appfw::state_json_decode(text, value)) {
            return eval::Value::of_float(value);
        }
    } else if (type == "string" || type == "color") {
        std::string value;
        if (tessera::appfw::state_json_decode(text, value)) {
            return eval::Value::of_string(std::move(value));
        }
    }
    return std::nullopt;
}

std::optional<std::string> encode_persisted(const eval::Value& value, bool json) {
    if (const std::string* text = value.as_string()) {
        return json ? tessera::appfw::state_json_encode(*text) : *text;
    }
    if (!json) {
        return std::nullopt;
    }
    if (const bool* flag = value.as_bool()) {
        return tessera::appfw::state_json_encode(*flag);
    }
    if (const std::int32_t* whole = value.as_int()) {
        return tessera::appfw::state_json_encode(*whole);
    }
    if (const double* number = value.as_float()) {
        return tessera::appfw::state_json_encode(*number);
    }
    return std::nullopt;
}

} // namespace tessera::compiler::codegen::cli
