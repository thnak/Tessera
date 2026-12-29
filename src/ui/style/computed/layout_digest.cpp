// SPDX-License-Identifier: MIT
//
// The layout half of a computed style, as a digest (issue #735, slice A). It lives in the style
// module because `tessera_layout` depends on `tessera_style`: the layout signature folds this in,
// and the layout-unchanged gate compares it before and after a restyle, but neither may be a
// dependency of the style engine.
//
// The property set is exactly the one `layout_signature` documents - the longhands `apply_style`,
// `child_layout_order` and `text_style_from` read, minus the paint-only `text-overflow`. It is kept
// here, beside the digest, so there is one list rather than two that can drift.

#include "tessera/ui/style/computed/layout_digest.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::ui::style {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

// Sorted by byte value so binary search and a compile-time order check apply.
// `scrollbar-gutter` is layout input (it reserves the overlay scrollbar width), and so is
// `scrollbar-width`, which sets that reserved width (auto 8 px, thin 4 px, none 0); the other
// scroll style properties (`scroll-behavior`, `overscroll-behavior`, `overscroll-effect`) are
// runtime inputs for the scroll controller and are deliberately absent so changing one never
// reflows.
constexpr std::array<std::string_view, 101> kLayoutProperties = {{
    "align-content",
    "align-items",
    "align-self",
    "aspect-ratio",
    "border-bottom-style",
    "border-bottom-width",
    "border-collapse",
    "border-inline-end-style",
    "border-inline-end-width",
    "border-inline-start-style",
    "border-inline-start-width",
    "border-left-style",
    "border-left-width",
    "border-right-style",
    "border-right-width",
    "border-spacing",
    "border-top-style",
    "border-top-width",
    "box-sizing",
    "caption-side",
    "column-gap",
    // Counter values change a marker's text and, for an `inside` marker, the first-line box it
    // reserves (docs/design/counters.md).
    "counter-increment",
    "counter-reset",
    "counter-set",
    "direction",
    "display",
    "field-sizing",
    "flex-basis",
    "flex-direction",
    "flex-grow",
    "flex-shrink",
    "flex-wrap",
    "font-family",
    "font-feature-settings",
    "font-kerning",
    "font-size",
    "font-style",
    "font-variant-alternates",
    "font-variant-caps",
    "font-variant-east-asian",
    "font-variant-ligatures",
    "font-variant-numeric",
    "font-variant-position",
    "font-weight",
    "grid-auto-columns",
    "grid-auto-flow",
    "grid-auto-rows",
    "grid-column",
    "grid-row",
    "grid-template-areas",
    "grid-template-columns",
    "grid-template-rows",
    "height",
    "inset-inline-end",
    "inset-inline-start",
    "justify-content",
    "justify-items",
    "justify-self",
    "left",
    "letter-spacing",
    "line-clamp",
    "line-height",
    "list-style-image",
    "list-style-position",
    "list-style-type",
    "margin-bottom",
    "margin-inline-end",
    "margin-inline-start",
    "margin-left",
    "margin-right",
    "margin-top",
    "max-height",
    "max-width",
    "min-height",
    "min-width",
    "order",
    "overflow-wrap",
    "overflow-x",
    "overflow-y",
    "padding-bottom",
    "padding-inline-end",
    "padding-inline-start",
    "padding-left",
    "padding-right",
    "padding-top",
    "position",
    "right",
    "row-gap",
    "scrollbar-gutter",
    "scrollbar-width",
    "table-layout",
    "text-indent",
    "text-transform",
    "text-wrap",
    "top",
    "vertical-align",
    "white-space",
    "white-space-collapse",
    "width",
    "word-break",
    "word-spacing",
}};

constexpr bool properties_are_sorted() {
    for (std::size_t i = 1; i < kLayoutProperties.size(); ++i) {
        if (!(kLayoutProperties[i - 1] < kLayoutProperties[i])) {
            return false;
        }
    }
    return true;
}

static_assert(properties_are_sorted(), "kLayoutProperties must stay sorted for binary search");

// Framing bytes keep the hash unambiguous: a property index and its value are delimited, so
// shifting bytes between fields changes the digest.
constexpr std::uint8_t kProperty = 0x50;
constexpr std::uint8_t kRaw = 0x52;
constexpr std::uint8_t kTyped = 0x54;

class Hasher {
public:
    void u8(std::uint8_t value) noexcept {
        state_ = (state_ ^ value) * kFnvPrime;
    }

    void u32(std::uint32_t value) noexcept {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            u8(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }

    void bytes(std::string_view value) noexcept {
        u32(static_cast<std::uint32_t>(value.size()));
        for (const char c : value) {
            u8(static_cast<std::uint8_t>(c));
        }
    }

    [[nodiscard]] std::uint64_t value() const noexcept {
        return state_;
    }

private:
    std::uint64_t state_ = kFnvOffset;
};

// The index of `name` in the layout property set, or kLayoutProperties.size() when the property is
// paint-only/unknown and must not invalidate a layout.
std::size_t layout_property_index(std::string_view name) noexcept {
    const auto found = std::lower_bound(kLayoutProperties.begin(), kLayoutProperties.end(), name);
    if (found == kLayoutProperties.end() || *found != name) {
        return kLayoutProperties.size();
    }
    return static_cast<std::size_t>(found - kLayoutProperties.begin());
}

// One typed value folded into the digest: its kind, unit and payload (the tables are shared per
// sheet, so equal styles over the same defaults hash alike without deriving text).
void hash_typed(Hasher& hasher, const ComputedValue& value) noexcept {
    hasher.u8(kTyped);
    hasher.u8(static_cast<std::uint8_t>(value.tag));
    hasher.u8(static_cast<std::uint8_t>(value.unit));
    hasher.u32(value.payload);
}

// The old walk, for a bare style that carries no defaults table: it merges nothing, so its own raw
// and typed entries are the whole effective style. Both sequences are sorted by name, so one merge
// walk hashes them in effective-style order without deriving the text view.
std::uint64_t digest_of_entries(const ComputedStyle& style) {
    Hasher hasher;
    const ComputedStyle::Entries& raw = style.raw_delta();
    const std::span<const ComputedValue> typed = style.typed_delta();
    std::size_t ri = 0;
    std::size_t ti = 0;
    while (ri < raw.size() || ti < typed.size()) {
        const std::string_view raw_name = ri < raw.size() ? raw[ri].first : std::string_view{};
        const std::string_view typed_name =
            ti < typed.size() ? property_name(typed[ti].id) : std::string_view{};
        const bool take_raw = ti >= typed.size() || (ri < raw.size() && raw_name <= typed_name);
        const std::string_view name = take_raw ? raw_name : typed_name;
        const std::size_t index = layout_property_index(name);
        if (index != kLayoutProperties.size()) {
            hasher.u8(kProperty);
            hasher.u32(static_cast<std::uint32_t>(index));
            if (take_raw) {
                hasher.u8(kRaw);
                hasher.bytes(raw[ri].second);
            } else {
                hash_typed(hasher, typed[ti]);
            }
        }
        if (take_raw) {
            ++ri;
            if (ti < typed.size() && typed_name == raw_name) {
                ++ti;
            }
        } else {
            ++ti;
        }
    }
    return hasher.value();
}

// The digest of the defaults' own layout values, once per table. Every style computed against the
// table starts from it, so the per-style work is only what the style changes.
std::uint64_t defaults_base(const StyleDefaults& defaults) {
    const std::uint64_t cached = defaults.cached_layout_base();
    if (cached != 0) {
        return cached;
    }
    Hasher hasher;
    for (std::size_t index = 0; index < kLayoutProperties.size(); ++index) {
        if (const StyleValue initial = defaults.find(kLayoutProperties[index])) {
            hasher.u8(kProperty);
            hasher.u32(static_cast<std::uint32_t>(index));
            hasher.u8(kRaw);
            hasher.bytes(*initial);
        }
    }
    defaults.cache_layout_base(hasher.value());
    return defaults.cached_layout_base();
}

// A style over a defaults table is that table plus a handful of entries, so its digest is the
// table's base plus the layout entries that differ from the default. A write equal to the default
// is dropped by the writer, which keeps the digest a function of the effective style: an explicit
// default hashes like an implicit one. This replaces a merge walk over ~100 effective entries per
// distinct style and never materialises the derived text view.
std::uint64_t digest_of_delta(const ComputedStyle& style, const StyleDefaults& defaults) {
    Hasher hasher;
    hasher.u32(static_cast<std::uint32_t>(defaults_base(defaults)));
    hasher.u32(static_cast<std::uint32_t>(defaults_base(defaults) >> 32U));
    for (const auto& [name, value] : style.raw_delta()) {
        const std::size_t index = layout_property_index(name);
        if (index == kLayoutProperties.size()) {
            continue;
        }
        hasher.u8(kProperty);
        hasher.u32(static_cast<std::uint32_t>(index));
        hasher.u8(kRaw);
        hasher.bytes(value);
    }
    for (const ComputedValue& value : style.typed_delta()) {
        const std::size_t index = layout_property_index(property_name(value.id));
        if (index == kLayoutProperties.size()) {
            continue;
        }
        hasher.u8(kProperty);
        hasher.u32(static_cast<std::uint32_t>(index));
        hash_typed(hasher, value);
    }
    return hasher.value();
}

} // namespace

bool is_layout_property(std::string_view property) noexcept {
    return layout_property_index(property) != kLayoutProperties.size();
}

std::uint64_t layout_digest(const ComputedStyle& style) noexcept {
    const std::uint64_t cached = style.cached_digest();
    if (cached != 0) {
        return cached;
    }
    const StyleDefaults* defaults = style.defaults();
    style.cache_digest(defaults != nullptr ? digest_of_delta(style, *defaults)
                                           : digest_of_entries(style));
    // `cache_digest` maps a zero digest to one, so read it back rather than returning the raw
    // value: every caller must agree on the stored form.
    return style.cached_digest();
}

} // namespace tessera::ui::style
