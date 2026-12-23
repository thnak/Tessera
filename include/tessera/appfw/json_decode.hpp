// SPDX-License-Identifier: MIT
//
// Typed JSON decoding for the `fetch` shim (ADR-075 section 2): what `r.json<T>()` compiles to. The
// compiler emits only one small `tessera_decode` per record it fetches (in the record's own
// namespace, found by argument-dependent lookup); everything else, and every rule, is here.
//
// The rules are lenient the way TypeScript is, and never produce an untyped value: extra object
// members are ignored; a missing or null member is allowed only where the type is `T | null`; a
// JSON number decodes into a floating type always and into an integer type only when it is an
// integer in range; anything else is an error that names the path.

#pragma once

#include "tessera/harness/json_value.hpp"

#include <concepts>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace tessera::appfw {

using JsonValue = tessera::harness::JsonValue;

// Where and why a decode failed. `path` is written innermost first as the failure unwinds.
struct DecodeError {
    std::string path;
    std::string message;

    // Fails with `what`; returns false so a decoder can `return error.fail(...)`.
    bool fail(std::string_view what) {
        message = what;
        return false;
    }
    bool within(std::string_view segment) {
        path.insert(0, segment);
        return false;
    }
    [[nodiscard]] std::string text() const {
        return path.empty() ? message : message + " at $" + path;
    }
};

// Declared before any definition so a nested container finds every overload.
inline bool tessera_decode(const JsonValue& value, bool& out, DecodeError& error);
inline bool tessera_decode(const JsonValue& value, std::string& out, DecodeError& error);
template<std::integral T>
    requires(!std::same_as<T, bool>)
bool tessera_decode(const JsonValue& value, T& out, DecodeError& error);
template<std::floating_point T>
bool tessera_decode(const JsonValue& value, T& out, DecodeError& error);
template<typename T>
bool tessera_decode(const JsonValue& value, std::vector<T>& out, DecodeError& error);
template<typename T>
bool tessera_decode(const JsonValue& value, std::optional<T>& out, DecodeError& error);

inline bool tessera_decode(const JsonValue& value, bool& out, DecodeError& error) {
    const std::optional<bool> read = value.as_bool();
    if (!read) {
        return error.fail("expected a boolean");
    }
    out = *read;
    return true;
}

inline bool tessera_decode(const JsonValue& value, std::string& out, DecodeError& error) {
    const std::optional<std::string_view> read = value.as_string();
    if (!read) {
        return error.fail("expected a string");
    }
    out.assign(*read);
    return true;
}

template<std::integral T>
    requires(!std::same_as<T, bool>)
bool tessera_decode(const JsonValue& value, T& out, DecodeError& error) {
    const auto read = value.as_integer();
    if (!read || !std::in_range<T>(*read)) {
        return error.fail("expected an integer");
    }
    out = static_cast<T>(*read);
    return true;
}

template<std::floating_point T>
bool tessera_decode(const JsonValue& value, T& out, DecodeError& error) {
    const std::optional<double> read = value.as_number();
    if (!read) {
        return error.fail("expected a number");
    }
    out = static_cast<T>(*read);
    return true;
}

template<typename T>
bool tessera_decode(const JsonValue& value, std::vector<T>& out, DecodeError& error) {
    const JsonValue::Array* array = value.as_array();
    if (array == nullptr) {
        return error.fail("expected an array");
    }
    out.clear();
    out.reserve(array->size());
    for (std::size_t index = 0; index < array->size(); ++index) {
        T element{};
        if (!tessera_decode((*array)[index], element, error)) {
            return error.within("[" + std::to_string(index) + "]");
        }
        out.push_back(std::move(element));
    }
    return true;
}

template<typename T>
bool tessera_decode(const JsonValue& value, std::optional<T>& out, DecodeError& error) {
    if (value.is_null()) {
        out.reset();
        return true;
    }
    T inner{};
    if (!tessera_decode(value, inner, error)) {
        return false;
    }
    out = std::move(inner);
    return true;
}

template<typename T> inline constexpr bool kIsOptional = false;
template<typename T> inline constexpr bool kIsOptional<std::optional<T>> = true;

// The entry check of a generated record decoder.
inline bool expect_object(const JsonValue& value, DecodeError& error) {
    return value.is_object() || error.fail("expected an object");
}

// One member of a record: absent is the same as null, which only an optional member accepts.
template<typename T>
bool decode_member(const JsonValue& object, std::string_view name, T& out, DecodeError& error) {
    const JsonValue* member = object.find(name);
    if (member == nullptr) {
        if constexpr (kIsOptional<T>) {
            out.reset();
            return true;
        } else {
            error.fail("missing member");
            return error.within("." + std::string(name));
        }
    } else {
        return tessera_decode(*member, out, error) || error.within("." + std::string(name));
    }
}

} // namespace tessera::appfw
