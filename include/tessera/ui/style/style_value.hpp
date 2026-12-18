// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// A property value that may be absent: what `ComputedStyle::find` returns. It replaces the
// `const std::string*` the lookups used to hand out, and reads the same way (`if (value)`,
// `*value`, `value->size()`, `value == nullptr`), but names no storage type: the value is a view,
// so how a style keeps its entries (today a `std::string` each) can change without touching the
// hundred places that read one. Absent and empty are different: an empty value is present.
//
// The view is valid while the style it came from is neither mutated nor destroyed, the same
// contract the pointer had. It is two words; pass it by value.
class StyleValue {
public:
    constexpr StyleValue() noexcept = default;
    // The lookups wrap the entry they found: null is absent.
    StyleValue(const std::string* stored) noexcept // NOLINT(google-explicit-constructor)
        : view_(stored != nullptr ? std::string_view(*stored) : std::string_view{}),
          present_(stored != nullptr) {}
    constexpr StyleValue(std::string_view value) noexcept // NOLINT(google-explicit-constructor)
        : view_(value),
          present_(true) {}
    constexpr StyleValue(std::nullptr_t) noexcept {} // NOLINT(google-explicit-constructor)

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return present_;
    }
    [[nodiscard]] constexpr bool has_value() const noexcept {
        return present_;
    }
    [[nodiscard]] constexpr const std::string_view& operator*() const noexcept {
        return view_;
    }
    [[nodiscard]] constexpr const std::string_view* operator->() const noexcept {
        return &view_;
    }
    [[nodiscard]] constexpr std::string_view value_or(std::string_view fallback) const noexcept {
        return present_ ? view_ : fallback;
    }

    [[nodiscard]] friend constexpr bool operator==(const StyleValue& value,
                                                   std::nullptr_t) noexcept {
        return !value.present_;
    }

private:
    std::string_view view_;
    bool present_ = false;
};

// Case-sensitive keyword comparison for computed-value tokens that are already trimmed and
// lower-cased. One helper keeps the hot passes free of literal `==` comparisons (ADR-086 gate).
[[nodiscard]] inline bool keyword_equals(std::string_view value,
                                         std::string_view keyword) noexcept {
    return value == keyword;
}

} // namespace tessera::ui::style
