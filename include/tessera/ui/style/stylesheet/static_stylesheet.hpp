// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/static_names.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The production form of a stylesheet (ADR-120): constexpr typed tables the generator writes into
// the application, in place of the serialized blob of ADR-048. Nothing is parsed at start-up and
// there is no payload to hash or validate: the engine reads the arrays in the binary. Selector
// names are build-time symbols (static_names.hpp), property ids and typed values are numbers, and
// the strings that remain (an attribute value, a declaration's text, a layer name) are views into
// the binary.
//
// The tables are flat. Every list is a `StaticRange` (begin, count) into one array of its element
// type, so a sheet is about twenty arrays and no pointer. `materialize_static_stylesheet` builds
// the `PreparedStyleSheet` the cascade resolves; it is the whole of the per-sheet start-up work, it
// copies no selector name (a symbol is a number) and parses nothing. The byte blob stays for design
// time and hot reload, where sheets arrive at run time.
//
// The declared text of each declaration is still carried, next to its typed value, because the
// cascade reads text until ADR-085's storage change lands; `typed` is what that change will read.
namespace tessera::ui::style {

struct StaticRange {
    std::uint32_t begin = 0;
    std::uint32_t count = 0;
};

struct StaticDeclaration {
    std::string_view property;
    std::string_view value;
    std::uint64_t offset = 0;
    bool important = false;
    // The scalar form of `value` when it has one (a keyword, number, length, percentage, time,
    // angle or colour), with indices into the sheet's `keywords` and `colors`; `ValueTag::None`
    // when the value needs the aggregate or hole forms ADR-085 has not typed yet.
    ComputedValue typed;
};

struct StaticAggregate {
    std::uint8_t kind = 0; // AggregateKind
    std::string_view text;
};

struct StaticAttribute {
    Symbol name = Symbol::None;
    std::string_view value;
    std::uint8_t op = 0;
    bool case_insensitive = false;
};

struct StaticPseudo {
    std::string_view name;
    std::string_view argument;
    std::int32_t nested = -1; // index into `selector_lists`, or -1
    bool pseudo_element = false;
};

struct StaticCompound {
    Symbol tag = Symbol::None;
    Symbol id = Symbol::None;
    StaticRange classes;    // into `classes`
    StaticRange attributes; // into `attributes`
    StaticRange pseudos;    // into `pseudos`
};

struct StaticComplex {
    StaticRange compounds;   // into `compounds`
    StaticRange combinators; // into `combinators`
};

struct StaticMediaCondition {
    std::string_view value;
    std::string_view upper_value;
    std::uint8_t feature = 0;
    std::uint8_t comparison = 0;
    std::uint8_t upper_comparison = 0;
};

struct StaticMediaQuery {
    std::string_view type;
    StaticRange conditions; // into `media_conditions`
    bool negated = false;
};

struct StaticContainerCondition {
    double value = 0.0;
    std::uint8_t axis = 0;
    std::uint8_t op = 0;
};

struct StaticContainerQuery {
    std::string_view name;
    StaticRange conditions; // into `container_conditions`
    std::uint8_t join = 0;  // a `ContainerJoin`: all (0), any (1) or not (2)
};

struct StaticScope {
    std::int32_t start = -1; // index into `selector_lists`
    std::int32_t end = -1;   // index into `selector_lists`, or -1 when the scope runs to the leaves
};

struct StaticKeyframeStep {
    double offset = 0.0;
    StaticRange declarations; // into `declarations`
};

struct StaticDiagnostic {
    std::uint8_t kind = 0;
    std::uint64_t offset = 0;
    std::string_view property;
    std::string_view message;
};

struct StaticItem {
    std::uint8_t kind = 0;       // PreparedItemKind
    StaticRange media;           // into `refs`: indices into `media_lists`
    std::int32_t selectors = -1; // Rule: index into `selector_lists`
    StaticRange declarations;    // Rule: into `declarations`
    std::uint32_t layer = kUnlayeredLayer;
    StaticRange containers;          // Rule: into `refs`: indices into `container_queries`
    StaticRange scopes;              // Rule: into `refs`: indices into `scopes`
    StaticRange layer_refs;          // Layer: into `refs`: layer indices
    std::int32_t container = -1;     // Container: index into `container_queries`
    std::string_view keyframes_name; // Keyframes
    StaticRange keyframe_steps;      // Keyframes: into `keyframe_steps`
    bool starting_style = false;     // Rule: from an `@starting-style` block (issue #1313)
};

// One `@property` registration (issue #1307), in source order.
struct StaticPropertyRegistration {
    std::string_view name;
    std::string_view syntax;
    std::string_view initial_value;
    std::uint64_t offset = 0;
    bool universal = false;
    bool inherits = false;
    bool has_initial_value = false;
};

struct StaticFontFeatureAlias {
    std::string_view name;
    StaticRange values;    // into `refs`: feature indices
    std::uint8_t kind = 0; // FontFeatureValuesKind
};

// One `@font-feature-values` block (issue #1031).
struct StaticFontFeatureValues {
    std::string_view family;
    StaticRange media;   // into `refs`: indices into `media_lists`
    StaticRange aliases; // into `font_feature_aliases`
};

// The whole sheet as spans over constexpr arrays. Trivially copyable; a generated header holds one
// per sheet.
struct StaticStyleSheetView {
    std::uint64_t source_hash = 0;
    std::span<const std::string_view> layers;
    std::span<const StaticDiagnostic> diagnostics;
    std::span<const StaticItem> items;
    std::span<const StaticDeclaration> declarations;
    std::span<const Symbol> classes;
    std::span<const StaticAttribute> attributes;
    std::span<const StaticPseudo> pseudos;
    std::span<const StaticCompound> compounds;
    std::span<const std::uint8_t> combinators;
    std::span<const StaticComplex> complexes;
    std::span<const StaticRange> selector_lists; // each into `complexes`
    std::span<const StaticMediaCondition> media_conditions;
    std::span<const StaticMediaQuery> media_queries;
    std::span<const StaticRange> media_lists; // each into `media_queries`
    std::span<const StaticContainerCondition> container_conditions;
    std::span<const StaticContainerQuery> container_queries;
    std::span<const StaticScope> scopes;
    std::span<const StaticKeyframeStep> keyframe_steps;
    std::span<const std::uint32_t> refs;
    // The sheet-local tables the typed values index.
    std::span<const std::string_view> keywords;
    std::span<const ColorRgba> colors;
    std::span<const StaticAggregate> aggregates;
    std::span<const StaticPropertyRegistration> property_registrations;
    std::span<const StaticFontFeatureValues> font_feature_values;
    std::span<const StaticFontFeatureAlias> font_feature_aliases;
};

// One embedded sheet as the generated `<module>_style_tables.hpp` lists it.
struct StaticStylesheet {
    std::string_view path;
    StaticStyleSheetView view;
};

// The table's data in vectors: what the flattener fills and the source writer prints. `view()`
// borrows it, so a test can materialize a sheet without generating any code.
struct FlatStyleSheet {
    std::uint64_t source_hash = 0;
    std::vector<std::string_view> layers;
    std::vector<StaticDiagnostic> diagnostics;
    std::vector<StaticItem> items;
    std::vector<StaticDeclaration> declarations;
    std::vector<Symbol> classes;
    std::vector<StaticAttribute> attributes;
    std::vector<StaticPseudo> pseudos;
    std::vector<StaticCompound> compounds;
    std::vector<std::uint8_t> combinators;
    std::vector<StaticComplex> complexes;
    std::vector<StaticRange> selector_lists;
    std::vector<StaticMediaCondition> media_conditions;
    std::vector<StaticMediaQuery> media_queries;
    std::vector<StaticRange> media_lists;
    std::vector<StaticContainerCondition> container_conditions;
    std::vector<StaticContainerQuery> container_queries;
    std::vector<StaticScope> scopes;
    std::vector<StaticKeyframeStep> keyframe_steps;
    std::vector<std::uint32_t> refs;
    std::vector<std::string_view> keywords;
    std::vector<ColorRgba> colors;
    std::vector<StaticAggregate> aggregates;
    std::vector<StaticPropertyRegistration> property_registrations;
    std::vector<StaticFontFeatureValues> font_feature_values;
    std::vector<StaticFontFeatureAlias> font_feature_aliases;
    // The characters the entries above view. A deque never moves its elements, so the views stay
    // valid while the table is moved; the table is not copyable for the same reason.
    std::deque<std::string> text;
    // Every symbol the sheet names, as the install entries its generated header registers.
    std::vector<std::string> symbol_names;

    FlatStyleSheet() = default;
    FlatStyleSheet(FlatStyleSheet&&) noexcept = default;
    FlatStyleSheet& operator=(FlatStyleSheet&&) noexcept = default;
    FlatStyleSheet(const FlatStyleSheet&) = delete;
    FlatStyleSheet& operator=(const FlatStyleSheet&) = delete;

    // Spans over this object's vectors; valid while the object is alive and unchanged.
    [[nodiscard]] StaticStyleSheetView view() const;
};

// The tables of `prepared`. Every name in a selector becomes its build-time symbol; the names are
// listed in `symbol_names` so the generated header can install them.
[[nodiscard]] FlatStyleSheet flatten_stylesheet(const PreparedStyleSheet& prepared);

// What the engine resolves from a table: the prepared model, built without parsing a token, a
// selector or a number, and without interning a name (the symbols are in the table). The result
// equals `prepare_stylesheet` of the source up to the properties `PreparedStyleSheet` does not
// serialize (`selector`, `offset`). Unlike the blob it carries `@property` registrations and
// `@font-feature-values` blocks.
[[nodiscard]] PreparedStyleSheet materialize_static_stylesheet(const StaticStyleSheetView& view);

// C++ source for the table of `flat` as `inline constexpr` arrays named with `identifier`, plus
// `k<identifier>View` (a `StaticStyleSheetView`) and an `inline const bool` that installs the
// sheet's symbols. Deterministic: equal input gives equal text. The text has no `#include` and no
// namespace; the generated header supplies both.
[[nodiscard]] std::string write_static_stylesheet_source(const FlatStyleSheet& flat,
                                                         std::string_view identifier);

} // namespace tessera::ui::style
