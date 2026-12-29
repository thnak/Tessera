// SPDX-License-Identifier: MIT
//
// Strict object reading for the updater's documents: every member is read once, and a member
// nobody asked for rejects the document.
#pragma once

#include "tessera/harness/json_parse.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw::update {

class JsonFields {
public:
    explicit JsonFields(const harness::JsonValue& value)
        : value_(value) {}

    // Absent and wrong-typed are the same failure: `ok()` turns false.
    std::string text(std::string_view key) {
        const auto* member = take(key, true);
        return read_text(member);
    }
    std::string optional_text(std::string_view key) {
        const auto* member = take(key, false);
        return member == nullptr ? std::string{} : read_text(member);
    }
    bool flag(std::string_view key, bool fallback) {
        const auto* member = take(key, false);
        if (member == nullptr) {
            return fallback;
        }
        const auto read = member->as_bool();
        ok_ = ok_ && read.has_value();
        return read.value_or(fallback);
    }
    std::uint64_t number(std::string_view key) {
        const auto* member = take(key, true);
        const auto read = member == nullptr ? std::nullopt : member->as_integer();
        ok_ = ok_ && read.has_value() && *read >= 0;
        return ok_ ? static_cast<std::uint64_t>(*read) : 0;
    }
    const harness::JsonValue* raw(std::string_view key, bool required) {
        return take(key, required);
    }
    // True when every required member was present and typed, and no member is left over.
    [[nodiscard]] bool complete() const noexcept {
        return ok_ && value_.is_object() && value_.size() == taken_;
    }

private:
    const harness::JsonValue* take(std::string_view key, bool required) {
        const auto* member = value_.find(key);
        if (member != nullptr) {
            ++taken_;
        } else if (required) {
            ok_ = false;
        }
        return member;
    }
    std::string read_text(const harness::JsonValue* member) {
        const auto read = member == nullptr ? std::nullopt : member->as_string();
        ok_ = ok_ && read.has_value();
        return std::string(read.value_or(std::string_view{}));
    }

    const harness::JsonValue& value_;
    std::size_t taken_ = 0;
    bool ok_ = true;
};

} // namespace tessera::appfw::update
