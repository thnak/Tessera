// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// `@font-feature-values` (CSS Fonts 4 section 6.8; issue #1031): the table that turns the alias
// names in `font-variant-alternates` (`stylistic(fancy)`, `swash(swirly)`, ...) into the OpenType
// feature tags and indices the shaper applies. The stylesheet parser retains every block, the
// compiled sheet flattens the blocks that apply into a `FontFeatureValuesTable`, and the style
// layer's alternates parser resolves a named argument against it for the element's font family.
//
// The table is a plain name lookup, not a cascade declaration: two `@font-feature-values` rules for
// the same family combine, and a repeated `<category> <name>` keeps the later definition (the CSS
// Fonts 4 rule for a name declared more than once).
namespace tessera::ui::style {

// The six category at-rules a `@font-feature-values` block may contain.
enum class FontFeatureValuesKind : std::uint8_t {
    Stylistic,
    Styleset,
    CharacterVariant,
    Swash,
    Ornaments,
    Annotation,
    kCount,
};

// One `<category> <name>: <integer>...` entry. `values` holds the feature indices the name selects:
// one for every category except `@styleset`, which names a list of stylistic-set indices.
struct FontFeatureValueAlias {
    FontFeatureValuesKind kind = FontFeatureValuesKind::Stylistic;
    std::string name;
    std::vector<std::uint32_t> values;
};

// One `@font-feature-values <family> { ... }` rule, with the `@media` queries that enclose it so
// the resolve stage can drop a block that does not apply. Not part of the serialized blob (like
// `@property` registrations); a blob-loaded sheet carries no table.
struct FontFeatureValuesBlock {
    std::string family;
    std::vector<MediaQueryList> media;
    std::vector<FontFeatureValueAlias> aliases;
};

struct FontFeatureValuesParseResult {
    FontFeatureValuesBlock block;
    // False when the rule has no block or names no family; a malformed entry inside a valid block
    // is skipped and leaves `ok` true (the tolerant-parser convention).
    bool ok = true;
};

// Parses one `@font-feature-values` at-rule. Unknown category at-rules and malformed entries are
// skipped.
[[nodiscard]] FontFeatureValuesParseResult parse_font_feature_values(const AtRule& at_rule);

// The resolved table a `CompiledStyleSheet` owns.
class FontFeatureValuesTable {
public:
    // Merges one block: each alias is keyed by (family, kind, name), and a later definition of the
    // same key replaces the earlier one.
    void add(const FontFeatureValuesBlock& block);
    // Adds a single alias, overriding an existing (family, kind, name).
    void insert(std::string_view family, FontFeatureValuesKind kind, std::string_view name,
                std::vector<std::uint32_t> values);
    // Merges `other` into this table, later definitions winning.
    void merge(const FontFeatureValuesTable& other);
    // The indices `name` selects for `kind`, trying every family in the computed `font-family` list
    // (a comma-separated list, quotation marks optional) in order. Null when no family names it.
    [[nodiscard]] const std::vector<std::uint32_t>*
    find(std::string_view family_list, FontFeatureValuesKind kind, std::string_view name) const;
    [[nodiscard]] bool empty() const {
        return entries_.empty();
    }

private:
    struct Entry {
        std::string family;
        FontFeatureValuesKind kind = FontFeatureValuesKind::Stylistic;
        std::string name;
        std::vector<std::uint32_t> values;
    };
    std::vector<Entry> entries_;
};

} // namespace tessera::ui::style
