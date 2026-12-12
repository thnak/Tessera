// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// The `font-variant-alternates` grammar (CSS Fonts 4 section 6.6, issue #1011; docs/design/text.md
// section 3.1): `normal | [ stylistic(n) || historical-forms || styleset(n#) ||
// character-variant(n#)
// || swash(n) || ornaments(n) || annotation(n) ]`. Each function appears at most once. The style
// layer judges the grammar and maps it to OpenType settings; the text layer applies them.
namespace tessera::ui::style {

class FontFeatureValuesTable;

inline constexpr std::string_view kFontVariantAlternatesProperty = "font-variant-alternates";

// One OpenType feature an alternates function selects (the FontVariantSetting shape, wider value).
struct FontVariantAlternateSetting {
    char tag[5];
    std::uint32_t value;
};

// Parses a whole value (case-insensitive). `normal` is valid and yields no settings. A function
// argument is a non-negative integer feature index (`swash(2)`, `styleset(1, 3)`) or an identifier
// naming a feature-value alias declared by an `@font-feature-values` rule. Without a table (this
// overload) an alias selects nothing, as CSS does for an unresolved name.
//
// **The resolving overload** below takes the compiled sheet's table and the element's computed
// `font-family` list: a name is looked up for each family in turn, and a name that resolves selects
// the same tags the integer form does (`stylistic` -> `salt`, `swash` -> `swsh`+`cswh`, `styleset`
// -> `ssNN`, `character-variant` -> `cvNN`, `ornaments` -> `ornm`, `annotation` -> `nalt`). A name
// the table does not have, or one declared only for a different family, selects nothing.
[[nodiscard]] std::optional<std::vector<FontVariantAlternateSetting>>
parse_font_variant_alternates(std::string_view value);

[[nodiscard]] std::optional<std::vector<FontVariantAlternateSetting>>
parse_font_variant_alternates(std::string_view value, const FontFeatureValuesTable& table,
                              std::string_view font_family);

// True for the words that start an alternates component in a `font-variant` shorthand value: the
// bare `historical-forms` and the six function names (matched on the name before `(`).
[[nodiscard]] bool is_font_variant_alternates_word(std::string_view lowered_word);

} // namespace tessera::ui::style
