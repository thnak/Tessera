// SPDX-License-Identifier: MIT

#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace tessera::ui::text {

// A process-wide handle to an immutable CSS `font-family` list, so a TextStyle, a TextDraw and a
// recorded paint op carry one byte instead of the list. 0 means "no list": the default family,
// which is the family of the first loaded face. Equal lists (after quote removal and ASCII
// lower-casing) share one id, so comparing and hashing ids is exact.
struct FontFamilyId {
    std::uint8_t value = 0;

    friend constexpr bool operator==(FontFamilyId, FontFamilyId) = default;
    friend constexpr auto operator<=>(FontFamilyId, FontFamilyId) = default;
};

// Distinct lists an app can use; past that a new list interns as 0 (the default family).
inline constexpr std::size_t kMaxInternedFontFamilies = 255;
// A list keeps at most this many names; the rest are ignored.
inline constexpr std::size_t kMaxFontFamilyNames = 16;

// A family name in its comparison form: surrounding quotes and white space removed, inner runs of
// white space collapsed to one space, ASCII lower-cased (CSS family names match ASCII
// case-insensitively).
[[nodiscard]] std::string normalize_font_family_name(std::string_view name);

// Interns a computed `font-family` value (comma-separated, quoted or bare names). Empty names are
// dropped; an empty list is id 0. Thread-safe.
[[nodiscard]] FontFamilyId intern_font_families(std::string_view css_list);

// The normalized names behind an id, in list order, stable for the life of the process. Id 0 and
// unknown ids resolve to an empty span.
[[nodiscard]] std::span<const std::string> resolve_font_families(FontFamilyId id);

// How many times the intern table was full and a new list fell back to the default family.
[[nodiscard]] std::uint64_t font_families_intern_dropped() noexcept;

} // namespace tessera::ui::text
