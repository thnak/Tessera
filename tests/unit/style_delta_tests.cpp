// SPDX-License-Identifier: MIT

// The computed style's representation (issue #735, slices E and F): a style is a delta over the
// registry's shared initial values, and every registered longhand has a stable small id. These pin
// the contracts the rest of the engine reads through: `find` sees the effective value, `contains`
// sees only what the style holds itself, `properties()` still enumerates the full sorted effective
// style, and `identity`/`cached_digest` keep their meaning across the change.

#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/computed/layout_digest.hpp"
#include "tessera/ui/style/computed/style_defaults.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/style_interner.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_delta: " << message << "\n";
        ++failures;
    }
}

void check_value(const style::ComputedStyle& computed, std::string_view property,
                 std::string_view expected, std::string_view message) {
    const auto value = computed.find(property);
    if (value == nullptr || *value != expected) {
        tessera::testing::err() << "style_delta: " << message << " (" << property << " = "
                                << (value == nullptr ? "<absent>" : *value) << ", expected "
                                << expected << ")\n";
        ++failures;
    }
}

// How many registered longhands carry an initial value: the size of the effective style.
std::size_t initial_longhand_count(const style::PropertyRegistry& registry) {
    std::size_t count = 0;
    for (const std::string_view name : registry.longhand_names()) {
        const style::PropertyInfo* info = registry.find(name);
        if (info != nullptr && !info->initial.empty()) {
            ++count;
        }
    }
    return count;
}

// A style computed by the registry reads a default through `find` without holding it, and the delta
// stays empty: that is the whole point of slice F.
void test_defaults_are_not_stored() {
    const style::PropertyRegistry registry;
    const style::ComputedStyle initial = registry.initial_style();
    check(initial.delta().empty(), "an initial style holds no entries of its own");
    check(initial.properties().size() == initial_longhand_count(registry),
          "the effective style is every longhand with an initial value");
    check_value(initial, "display", "inline", "a default reads through find");
    check_value(initial, "color", "black", "an inherited default reads through find");
    // `contains` is the narrower question, and the cascade tests depend on it staying narrow.
    check(!initial.contains("display"), "contains does not report a default");
    check(!initial.contains("color"), "contains does not report an inherited default");
    // A longhand with no initial value is absent until declared, so it is not in the effective
    // style.
    check(initial.find("animation-name") == nullptr, "a longhand with no initial value is absent");
}

// A value equal to the default is not stored: the effective style is identical either way, and this
// is what keeps a node's style a handful of entries.
void test_redundant_writes_are_dropped() {
    const style::PropertyRegistry registry;
    style::ComputedStyle computed = registry.initial_style();
    computed.set("display", "inline");
    check(computed.delta().empty(), "writing the default value stores nothing");
    check_value(computed, "display", "inline", "the effective value is still the default");

    computed.set("display", "flex");
    check(computed.delta().size() == 1, "a differing value is stored");
    check_value(computed, "display", "flex", "the stored value wins over the default");

    computed.set("display", "inline");
    check(computed.delta().empty(), "writing the default back drops the entry");
    check_value(computed, "display", "inline", "the default is visible again");
}

// `properties()` is the effective style: sorted, complete, and equal to what a fully materialized
// style would have held before the change.
void test_properties_is_the_effective_style() {
    const style::PropertyRegistry registry;
    style::ComputedStyle computed = registry.initial_style();
    computed.set("display", "flex");
    computed.set("--accent", "purple");

    check(computed.properties().size() == initial_longhand_count(registry) + 1,
          "the effective style is the defaults plus the custom property");
    bool sorted = true;
    std::string_view previous;
    std::size_t seen = 0;
    for (const auto& [name, value] : computed.properties()) {
        (void)value;
        if (seen != 0 && !(previous < name)) {
            sorted = false;
        }
        previous = name;
        ++seen;
    }
    check(sorted, "the effective style is sorted by name");
    check(seen == computed.properties().size(), "the walk visits every entry");
    check_value(computed, "--accent", "purple", "a custom property is stored and found");
    check(computed.contains("--accent"), "a custom property is held by the style");
}

// The layout digest folds the effective style, so a default and an explicitly written default must
// hash the same: the layout gate compares digests across a restyle.
void test_layout_digest_sees_defaults() {
    const style::PropertyRegistry registry;
    style::ComputedStyle implicit = registry.initial_style();
    style::ComputedStyle explicit_default = registry.initial_style();
    explicit_default.set("width", "auto");
    check(style::layout_digest(implicit) == style::layout_digest(explicit_default),
          "a default and an explicit default hash the same");

    style::ComputedStyle changed = registry.initial_style();
    changed.set("width", "200px");
    check(style::layout_digest(implicit) != style::layout_digest(changed),
          "a differing layout value moves the digest");

    // A paint-only change must not move it.
    style::ComputedStyle painted = registry.initial_style();
    painted.set("background-color", "red");
    check(style::layout_digest(implicit) == style::layout_digest(painted),
          "a paint-only change keeps the digest");
}

// The digest is computed from the delta plus a per-table base, not from the merged view, so pin it
// against the merged view: over one registry, two styles hash alike exactly when their effective
// layout values are equal. Insertion order, an explicit default and paint-only entries must not
// matter; any layout value that differs from the default must.
void test_layout_digest_follows_effective_layout() {
    const style::PropertyRegistry registry;
    std::vector<style::ComputedStyle> styles;
    const auto make = [&](std::initializer_list<std::pair<const char*, const char*>> entries) {
        style::ComputedStyle style = registry.initial_style();
        for (const auto& [name, value] : entries) {
            style.set(name, value);
        }
        styles.push_back(std::move(style));
    };
    make({});
    make({{"width", "auto"}});
    make({{"width", "200px"}});
    make({{"width", "200px"}, {"display", "flex"}});
    make({{"display", "flex"}, {"width", "200px"}});
    make({{"display", "flex"}});
    make({{"display", "flex"}, {"color", "red"}});
    make({{"align-content", "center"}});
    make({{"word-spacing", "2px"}});
    make({{"background-color", "red"}, {"z-index", "3"}});
    make({{"--accent", "purple"}});
    make({{"font-size", "20px"}, {"line-height", "1.5"}});
    make({{"font-size", "20px"}, {"line-height", "normal"}});

    const auto layout_values = [](const style::ComputedStyle& style) {
        std::string joined;
        for (const auto& [name, value] : style.properties()) {
            if (style::is_layout_property(name)) {
                joined.append(name).append("=").append(value).append(";");
            }
        }
        return joined;
    };
    for (std::size_t a = 0; a < styles.size(); ++a) {
        for (std::size_t b = 0; b < styles.size(); ++b) {
            const bool same_layout = layout_values(styles[a]) == layout_values(styles[b]);
            const bool same_digest =
                style::layout_digest(styles[a]) == style::layout_digest(styles[b]);
            check(same_layout == same_digest,
                  "the digest is equal exactly when the effective layout values are");
        }
    }
}

// Copy-on-write still holds across the delta: a copy shares, the first write clones, and the digest
// lives with the shared entries.
void test_copy_on_write_with_defaults() {
    const style::PropertyRegistry registry;
    style::ComputedStyle original = registry.initial_style();
    original.set("width", "10px");
    style::ComputedStyle copy = original;
    check(copy.same_entries(original), "a copy shares the entries");
    original.cache_digest(42);
    check(copy.cached_digest() == 42, "the digest lives with the shared entries");

    copy.set("width", "20px");
    check(!copy.same_entries(original), "a write clones the shared entries");
    check_value(original, "width", "10px", "the original keeps its value");
    check_value(copy, "width", "20px", "the copy holds the new value");
    check(original.cached_digest() == 42, "the original keeps its digest");
    check(copy.cached_digest() == 0, "a clone has no cached digest");
    // The clone is still a delta over the same defaults, so a default read survives the clone.
    check_value(copy, "display", "inline", "a clone keeps the defaults it was computed against");
}

// Every registered longhand has a stable id, and the id round-trips to the same name and initial.
void test_ids_are_stable() {
    const style::PropertyRegistry registry;
    const auto& defaults = *registry.defaults();
    check(defaults.size() > 0, "the defaults table is populated");
    bool round_trips = true;
    for (std::uint16_t id = 0; id < defaults.size(); ++id) {
        const std::string_view name = defaults.name_of(id);
        if (name.empty() || defaults.id(name) != id) {
            round_trips = false;
        }
    }
    check(round_trips, "every id round-trips through its name");
    check(defaults.id("display") != style::StyleDefaults::kNoId, "a registered name has an id");
    check(defaults.id("--accent") == style::StyleDefaults::kNoId, "a custom property has no id");
    check(defaults.id("not-a-property") == style::StyleDefaults::kNoId,
          "an unknown name has no id");
    // The registry's own lookup and the defaults table must agree on what exists.
    check(registry.find("display") != nullptr && defaults.find("display") != nullptr,
          "the registry and the defaults agree on a registered longhand");
    check(registry.find("not-a-property") == nullptr && defaults.find("not-a-property") == nullptr,
          "the registry and the defaults agree on an unknown name");
}

// A style with no defaults (what `compute_style` returns) holds every entry itself, which is what
// the cascade tests pin: `initial`/`unset` leave nothing behind.
void test_bare_style_holds_everything() {
    style::ComputedStyle bare;
    bare.set("color", "red");
    check(bare.contains("color"), "a bare style holds what it was given");
    check_value(bare, "color", "rgb(255, 0, 0)", "a bare style finds what it holds");
    check(bare.find("display") == nullptr, "a bare style has no defaults to fall back to");
    bare.erase("color");
    check(!bare.contains("color") && bare.find("color") == nullptr,
          "erasing a bare style leaves nothing");
}

// Slice 2: the typed delta is a PropertyId-sorted vector of ComputedValue entries stored behind
// the existing text API. Raw/unsettled values have no typed entry; typed writes keep the text that
// `find` returns, drop a write equal to the default, and follow the same copy-on-write rules.
void test_typed_delta_round_trip() {
    style::TypedTables tables;
    const auto width = style::parse_typed_value(style::PropertyId::Width, "12px", tables);
    const auto display = style::parse_typed_value(style::PropertyId::Display, "flex", tables);
    const auto color =
        style::parse_typed_value(style::PropertyId::BackgroundColor, "#1e293b", tables);
    if (!width || !display || !color) {
        check(false, "the scalar fixtures parse as typed values");
        return;
    }
    style::ComputedStyle style;
    style.attach_typed_tables(std::make_shared<style::TypedTables>(std::move(tables)));
    style.set_typed(style::PropertyId::Width, *width);
    style.set_typed(style::PropertyId::BackgroundColor, *color);
    style.set_typed(style::PropertyId::Display, *display);
    style.set("font-size", "calc(var(--s) + 2px)"); // a hole: raw text only
    style.set("token-a", "v");                      // an unregistered name: raw text only
    style.set("--accent", "purple");                // a custom property: never typed
    check_value(style, "width", "12px", "a typed write is visible through find");
    check_value(style, "display", "flex", "a typed keyword keeps its text");
    check_value(style, "background-color", "rgb(30, 41, 59)",
                "a typed colour projects its canonical text");
    check_value(style, "font-size", "calc(var(--s) + 2px)", "a raw fallback keeps its text");
    const auto typed_width = style.find_typed(style::PropertyId::Width);
    const auto typed_display = style.find_typed(style::PropertyId::Display);
    const auto typed_color = style.find_typed(style::PropertyId::BackgroundColor);
    check(typed_width && *typed_width == *width, "find_typed returns the typed length");
    check(typed_display && *typed_display == *display, "find_typed returns the typed keyword");
    check(typed_color && *typed_color == *color, "find_typed returns the typed colour");
    check(!style.find_typed(style::PropertyId::FontSize),
          "an unsettled raw value has no typed entry");
    check(!style.find_typed(style::PropertyId::ColumnGap), "an absent property has no typed entry");
    const std::span<const style::ComputedValue> typed = style.typed_delta();
    check(typed.size() == 3, "the typed delta holds only the three compatible scalar entries");
    check(typed.size() == 3 && typed[0].id < typed[1].id && typed[1].id < typed[2].id,
          "the typed delta is sorted by PropertyId");
    bool found_raw = false;
    bool found_registered = false;
    for (const auto& entry : style.delta()) {
        if (entry.first == "font-size") {
            found_raw = true;
        }
        for (const style::ComputedValue& value : typed) {
            found_registered = found_registered || value.id == style::property_id(entry.first);
        }
    }
    check(found_raw, "the ordinary text delta still carries the raw entry");
    check(found_registered, "the text delta and typed delta name the same registered properties");
}

void test_typed_defaults_raw_writes_and_erases() {
    const style::PropertyRegistry registry;
    style::TypedTables tables;
    const auto flex = style::parse_typed_value(style::PropertyId::Display, "flex", tables);
    const auto inline_kw = style::parse_typed_value(style::PropertyId::Display, "inline", tables);
    const auto auto_width = style::parse_typed_value(style::PropertyId::Width, "auto", tables);
    if (!flex || !inline_kw || !auto_width) {
        check(false, "the keyword fixtures parse");
        return;
    }
    auto shared_tables = std::make_shared<style::TypedTables>(std::move(tables));
    style::ComputedStyle style = registry.initial_style();
    style.attach_typed_tables(shared_tables);
    style.set_typed(style::PropertyId::Display, *inline_kw);
    check(style.delta().empty() && style.typed_delta().empty(),
          "a typed write equal to the default stores neither text nor typed entry");
    check(!style.find_typed(style::PropertyId::Display),
          "the dropped default has no typed delta entry");
    style.set_typed(style::PropertyId::Width, *auto_width);
    check(style.delta().empty() && style.typed_delta().empty(),
          "a typed dimension equal to the default is dropped too");

    style.set_typed(style::PropertyId::Display, *flex);
    check(style.find_typed(style::PropertyId::Display) &&
              *style.find_typed(style::PropertyId::Display) == *flex,
          "a differing typed value is stored");
    // `set` parses an inline typed value (ADR-085 slice 7e): a parseable write replaces the
    // sheet-table entry with the self-contained inline form, not a raw one.
    style.set("display", "flex");
    check(style.find_normalized("display") != nullptr &&
              *style.find_normalized("display") == "flex",
          "an inline write over a typed entry keeps the text");
    const auto inline_flex = style.find_typed(style::PropertyId::Display);
    check(inline_flex && inline_flex->tag == style::ValueTag::InlineKeyword,
          "an inline write stores the self-contained inline keyword");
    style.set("display", "var(--unknown)");
    check(style.find_typed(style::PropertyId::Display) == std::nullopt,
          "an untyped raw write clears the typed entry for that property");
    check(style.raw_delta().size() == 1 && style.raw_delta()[0].first == "display",
          "an untyped raw write stores the raw entry");

    const auto forty = style::parse_typed_value(style::PropertyId::Width, "44px", *shared_tables);
    if (!forty) {
        check(false, "the width fixture parses");
        return;
    }
    style.set_typed(style::PropertyId::Display, *flex);
    style.set_typed(style::PropertyId::Width, *forty);
    check(style.typed_delta().size() == 2, "two typed entries are held");
    style.erase("display");
    check(!style.find_typed(style::PropertyId::Display), "erase drops the typed entry");
    check(style.typed_delta().size() == 1, "the other typed entry survives an erase");
    style.erase_all({"display", "width"});
    check(style.typed_delta().empty(), "erase_all drops typed entries too");
    check_value(style, "display", "inline", "erase_all restores the default text view");
}

void test_typed_copy_on_write_and_merge() {
    style::TypedTables tables;
    const auto ten = style::parse_typed_value(style::PropertyId::Width, "10px", tables);
    const auto twenty = style::parse_typed_value(style::PropertyId::Width, "20px", tables);
    if (!ten || !twenty) {
        check(false, "the width fixtures parse");
        return;
    }
    auto shared_tables = std::make_shared<style::TypedTables>(std::move(tables));
    style::ComputedStyle original;
    original.attach_typed_tables(shared_tables);
    original.set_typed(style::PropertyId::Width, *ten);
    style::ComputedStyle copy = original;
    check(copy.same_entries(original) && copy.find_typed(style::PropertyId::Width) == ten,
          "a copy shares the typed storage");
    copy.set_typed(style::PropertyId::Width, *twenty);
    check(!copy.same_entries(original), "a typed write clones shared storage");
    check(original.find_typed(style::PropertyId::Width) == ten,
          "the original keeps its typed value");
    check(copy.find_typed(style::PropertyId::Width) == twenty,
          "the clone holds the new typed value");

    const auto height_twenty =
        style::parse_typed_value(style::PropertyId::Height, "20px", *shared_tables);
    if (!height_twenty) {
        check(false, "the height fixture parses");
        return;
    }
    style::ComputedStyle reserved = original;
    reserved.reserve_for_set(2);
    reserved.set_typed(style::PropertyId::Height, *height_twenty);
    check(original.find_typed(style::PropertyId::Height) == std::nullopt,
          "reserving a clone leaves the original's typed delta alone");
    check(reserved.find_typed(style::PropertyId::Width) == ten &&
              reserved.find_typed(style::PropertyId::Height) == height_twenty,
          "reserve_for_set keeps the typed entries");

    style::ComputedStyle::Entries defaults{{"column-gap", "normal"}, {"width", "99px"}};
    reserved.merge_missing(defaults);
    check_value(reserved, "column-gap", "normal", "merge_missing adds the missing text default");
    check_value(reserved, "width", "10px", "merge_missing keeps an existing value");
    check(reserved.find_typed(style::PropertyId::Width) == ten &&
              reserved.find_typed(style::PropertyId::Height) == height_twenty,
          "merge_missing keeps the typed delta");
}

void test_typed_inheritance() {
    style::TypedTables tables;
    const auto red = style::parse_typed_value(style::PropertyId::Color, "red", tables);
    if (!red) {
        check(false, "the colour fixture parses");
        return;
    }
    auto shared_tables = std::make_shared<style::TypedTables>(std::move(tables));
    style::ComputedStyle parent;
    parent.attach_typed_tables(shared_tables);
    parent.set_typed(style::PropertyId::Color, *red);
    style::CascadeTable empty;
    const style::ComputedStyle child = style::compute_style(&parent, empty);
    check_value(child, "color", "rgb(255, 0, 0)", "an inherited property keeps its text");
    check(child.find_typed(style::PropertyId::Color) == red,
          "an inherited property keeps its typed delta entry");

    style::CascadeTable inherit;
    inherit.add(style::CascadeDeclaration{"color", "inherit", false, style::Origin::Author, {}, 1});
    const style::ComputedStyle explicit_child = style::compute_style(&parent, inherit);
    check(explicit_child.find_typed(style::PropertyId::Color) == red,
          "`inherit` carries the typed delta entry too");
}

void test_typed_equality_and_interner() {
    style::TypedTables tables;
    const auto ten = style::parse_typed_value(style::PropertyId::Width, "10px", tables);
    if (!ten) {
        check(false, "the width fixture parses");
        return;
    }
    auto shared_tables = std::make_shared<style::TypedTables>(std::move(tables));
    style::ComputedStyle typed_a;
    typed_a.attach_typed_tables(shared_tables);
    typed_a.set_typed(style::PropertyId::Width, *ten);
    style::ComputedStyle typed_b;
    typed_b.attach_typed_tables(shared_tables);
    typed_b.set_typed(style::PropertyId::Width, *ten);
    style::ComputedStyle raw;
    raw.set("width", "calc(1px + var(--w))");
    check(typed_a.equals(typed_b), "equal typed styles compare equal");
    check(!typed_a.equals(raw), "a typed entry and a raw entry are not equal");

    style::StyleInterner interner;
    style::ComputedStyle interned_a = interner.intern(typed_a);
    style::ComputedStyle interned_b = interner.intern(typed_b);
    style::ComputedStyle interned_raw = interner.intern(raw);
    check(interned_a.same_entries(interned_b), "interner merges equal typed styles");
    check(!interned_a.same_entries(interned_raw),
          "interner does not merge a typed style with a raw one of the same text");
    check(interner.intern(typed_a).same_entries(interned_a),
          "interning a typed style again is a no-op");
    check(!interner.intern(style::ComputedStyle{}).same_entries(interned_a),
          "an empty style stays distinct from a typed one");
}

} // namespace

int main() {
    test_defaults_are_not_stored();
    test_redundant_writes_are_dropped();
    test_properties_is_the_effective_style();
    test_layout_digest_sees_defaults();
    test_layout_digest_follows_effective_layout();
    test_copy_on_write_with_defaults();
    test_ids_are_stable();
    test_bare_style_holds_everything();
    test_typed_delta_round_trip();
    test_typed_defaults_raw_writes_and_erases();
    test_typed_copy_on_write_and_merge();
    test_typed_inheritance();
    test_typed_equality_and_interner();
    if (failures != 0) {
        tessera::testing::err() << "style_delta: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "style_delta: ok\n";
    return 0;
}
