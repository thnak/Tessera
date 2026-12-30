// SPDX-License-Identifier: MIT
//
// The JSON form of a record, list or nullable value under `useStorageJson` (ADR-154,
// docs/specs/dom-substitutes-v1.md section 11). Codegen emits one `tessera_state_encode` and one
// `tessera_state_decode` per persisted record, in the record's own namespace (found by
// argument-dependent lookup); every other type, and every rule, is here. No RTTI, no reflection.
//
// The stored text is untrusted input: it is bounded by kStateJsonMaxBytes, parsed by the strict
// decoder (depth kMaxJsonDepth, valid UTF-8, no duplicate keys) and type-checked in full before any
// of it replaces the current value. Both directions run on a load, a write or a mount, never on a
// frame.
//
// Between app versions (there is no version number; the shape is the contract):
//   * a member the stored object lacks (the app added it) keeps the value already there, which is
//     the default's; a list element starts from the element type's zero value;
//   * a member the type lacks (the app removed it, or this is a downgrade) is ignored and the load
//     is "lossy", as is `null` where the type has none, so the original text is backed up;
//   * any other mismatch rejects the whole value: the default stays and the text is backed up.

#pragma once

#include "tessera/appfw/state_codec.hpp"
#include "tessera/appfw/state_storage.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/utf8.hpp"

#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {

// The largest text this codec writes or reads: the default `StorageConfig::max_entry_bytes`.
inline constexpr std::size_t kStateJsonMaxBytes = 4 * 1024 * 1024;

// What a decode had to drop.
struct StateDecode {
    bool lossy = false;
};

enum class StateRead : std::uint8_t { Ok, Lossy, Rejected };

// Declared before any definition so a nested container finds every overload.
inline void tessera_state_encode(std::string& out, bool value);
inline void tessera_state_encode(std::string& out, const std::string& value);
template<std::integral T>
    requires(!std::same_as<T, bool>)
void tessera_state_encode(std::string& out, T value);
template<std::floating_point T> void tessera_state_encode(std::string& out, T value);
template<typename T> void tessera_state_encode(std::string& out, const std::vector<T>& value);
template<typename T> void tessera_state_encode(std::string& out, const std::optional<T>& value);

inline bool tessera_state_decode(const harness::JsonValue& json, bool& out, StateDecode& context);
inline bool tessera_state_decode(const harness::JsonValue& json, std::string& out,
                                 StateDecode& context);
template<std::integral T>
    requires(!std::same_as<T, bool>)
bool tessera_state_decode(const harness::JsonValue& json, T& out, StateDecode& context);
template<std::floating_point T>
bool tessera_state_decode(const harness::JsonValue& json, T& out, StateDecode& context);
template<typename T>
bool tessera_state_decode(const harness::JsonValue& json, std::vector<T>& out,
                          StateDecode& context);
template<typename T>
bool tessera_state_decode(const harness::JsonValue& json, std::optional<T>& out,
                          StateDecode& context);

inline void tessera_state_encode(std::string& out, bool value) {
    out += value ? "true" : "false";
}
inline void tessera_state_encode(std::string& out, const std::string& value) {
    out += state_json_encode(std::string_view(value));
}
template<std::integral T>
    requires(!std::same_as<T, bool>)
void tessera_state_encode(std::string& out, T value) {
    out += std::to_string(value);
}
// NaN and infinity are written as `null` (as `JSON.stringify` does) and read back as NaN. A value
// that prints as an integer gets `.0`, so a large one is not read as an out-of-range integer.
template<std::floating_point T> void tessera_state_encode(std::string& out, T value) {
    if (!std::isfinite(value)) {
        out += "null";
        return;
    }
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    const std::string_view text(buffer, static_cast<std::size_t>(result.ptr - buffer));
    out += text;
    if (text.find_first_of(".e") == std::string_view::npos) {
        out += ".0";
    }
}
template<typename T> void tessera_state_encode(std::string& out, const std::vector<T>& value) {
    out += '[';
    bool first = true;
    for (const auto& element : value) {
        if (!first) {
            out += ',';
        }
        first = false;
        tessera_state_encode(out, element);
    }
    out += ']';
}
template<typename T> void tessera_state_encode(std::string& out, const std::optional<T>& value) {
    if (value) {
        tessera_state_encode(out, *value);
    } else {
        out += "null";
    }
}

// One member of a generated record encoder, after its opening `{`.
template<typename T>
void state_encode_member(std::string& out, std::string_view name, const T& value) {
    if (out.back() != '{') {
        out += ',';
    }
    out += state_json_encode(name);
    out += ':';
    tessera_state_encode(out, value);
}

inline bool tessera_state_decode(const harness::JsonValue& json, bool& out, StateDecode&) {
    const std::optional<bool> read = json.as_bool();
    if (read) {
        out = *read;
    }
    return read.has_value();
}
inline bool tessera_state_decode(const harness::JsonValue& json, std::string& out, StateDecode&) {
    const std::optional<std::string_view> read = json.as_string();
    if (read) {
        out.assign(*read);
    }
    return read.has_value();
}
template<std::integral T>
    requires(!std::same_as<T, bool>)
bool tessera_state_decode(const harness::JsonValue& json, T& out, StateDecode&) {
    const auto read = json.as_integer();
    if (!read || !std::in_range<T>(*read)) {
        return false;
    }
    out = static_cast<T>(*read);
    return true;
}
template<std::floating_point T>
bool tessera_state_decode(const harness::JsonValue& json, T& out, StateDecode&) {
    if (json.is_null()) {
        out = std::numeric_limits<T>::quiet_NaN();
        return true;
    }
    const std::optional<double> read = json.as_number();
    if (!read || std::abs(*read) > static_cast<double>(std::numeric_limits<T>::max())) {
        return false;
    }
    out = static_cast<T>(*read);
    return true;
}
template<typename T>
bool tessera_state_decode(const harness::JsonValue& json, std::vector<T>& out,
                          StateDecode& context) {
    const harness::JsonValue::Array* array = json.as_array();
    if (array == nullptr) {
        return false;
    }
    std::vector<T> elements;
    elements.reserve(array->size());
    for (const harness::JsonValue& item : *array) {
        T element{};
        if (!tessera_state_decode(item, element, context)) {
            return false;
        }
        elements.push_back(std::move(element));
    }
    out = std::move(elements);
    return true;
}
template<typename T>
bool tessera_state_decode(const harness::JsonValue& json, std::optional<T>& out,
                          StateDecode& context) {
    if (json.is_null()) {
        out.reset();
        return true;
    }
    T inner = out ? std::move(*out) : T{};
    if (!tessera_state_decode(json, inner, context)) {
        return false;
    }
    out = std::move(inner);
    return true;
}

template<typename T> inline constexpr bool kStateNullable = std::floating_point<T>;
template<typename T> inline constexpr bool kStateNullable<std::optional<T>> = true;

// One member of a generated record decoder; `found` counts the members the type knows.
template<typename T>
bool state_decode_member(const harness::JsonValue& object, std::string_view name, T& out,
                         std::size_t& found, StateDecode& context) {
    const harness::JsonValue* member = object.find(name);
    if (member == nullptr) {
        return true;
    }
    ++found;
    if constexpr (!kStateNullable<T>) {
        if (member->is_null()) {
            context.lossy = true;
            return true;
        }
    }
    return tessera_state_decode(*member, out, context);
}

// The last step of a generated record decoder.
inline bool state_decode_end(const harness::JsonValue& object, std::size_t found,
                             StateDecode& context) {
    context.lossy = context.lossy || object.size() > found;
    return true;
}

// Reads `text` over `value`. `value` changes only when the result is not `Rejected`.
template<typename T> [[nodiscard]] StateRead state_read(std::string_view text, T& value) {
    if (text.size() > kStateJsonMaxBytes) {
        return StateRead::Rejected;
    }
    const auto document = harness::parse_json(text);
    if (!document) {
        return StateRead::Rejected;
    }
    StateDecode context;
    T next = value;
    if (!tessera_state_decode(*document, next, context)) {
        return StateRead::Rejected;
    }
    value = std::move(next);
    return context.lossy ? StateRead::Lossy : StateRead::Ok;
}

// What a generated load callback does before it assigns: false keeps the current value.
template<typename T>
[[nodiscard]] bool state_load(StorageSlot& slot, std::string_view text, T& value) {
    const StateRead read = state_read(text, value);
    if (read == StateRead::Rejected) {
        slot.reject();
        return false;
    }
    if (read == StateRead::Lossy) {
        slot.keep_copy();
    }
    return true;
}

// What a generated `set` does. A value that could not be read back (too large, or a string that is
// not UTF-8) is not written: the stored value stays and the failure is counted.
template<typename T> void state_write(StorageSlot& slot, const T& value) {
    if (!slot.bound()) {
        return;
    }
    std::string text;
    tessera_state_encode(text, value);
    if (text.size() > kStateJsonMaxBytes || !harness::is_valid_utf8(text)) {
        slot.refuse();
        return;
    }
    slot.write(std::move(text));
}

} // namespace tessera::appfw
