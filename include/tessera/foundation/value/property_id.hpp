// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::ui::style {

// A dense id for every registered longhand (ADR-085). Ids follow the sorted-name order of
// `property_list.def`, so `StyleDefaults` ids are these values. A custom property (`--x`) has no
// `PropertyId`; it is a symbol (ADR-086).
enum class PropertyId : std::uint16_t {
#define TESSERA_STYLE_PROPERTY(id, name, initial, inherited) id,
#include "tessera/foundation/value/property_list.def"
#undef TESSERA_STYLE_PROPERTY
    Count,
};

inline constexpr std::size_t kPropertyCount = static_cast<std::size_t>(PropertyId::Count);

struct PropertyDef {
    const char* name;
    const char* initial;
    bool inherited;
};

inline constexpr std::array<PropertyDef, kPropertyCount> kPropertyTable = {{
#define TESSERA_STYLE_PROPERTY(id, name, initial, inherited) {name, initial, inherited},
#include "tessera/foundation/value/property_list.def"
#undef TESSERA_STYLE_PROPERTY
}};

namespace detail {

constexpr bool property_table_sorted() {
    for (std::size_t i = 1; i < kPropertyCount; ++i) {
        if (!(std::string_view(kPropertyTable[i - 1].name) <
              std::string_view(kPropertyTable[i].name))) {
            return false;
        }
    }
    return true;
}

} // namespace detail

static_assert(detail::property_table_sorted(),
              "property_list.def must be sorted by name, without duplicates");

[[nodiscard]] constexpr std::string_view property_name(PropertyId id) noexcept {
    return static_cast<std::size_t>(id) < kPropertyCount
               ? std::string_view(kPropertyTable[static_cast<std::size_t>(id)].name)
               : std::string_view{};
}

// The id of a registered longhand, or `PropertyId::Count` for anything else (a custom property, a
// shorthand, an unknown name). Usable at compile time, so a literal at a call site resolves to an
// integer with no lookup at run time.
// The enumerator spelling of `id` (`Width`), for callers that spell a typed setter call or a
// diagnostic (ADR-085 slice 6). Empty for `PropertyId::Count`.
[[nodiscard]] constexpr std::string_view property_enum_name(PropertyId id) noexcept {
    switch (id) {
#define TESSERA_STYLE_PROPERTY(Enumerator, name, initial, inherited)                               \
    case PropertyId::Enumerator:                                                                   \
        return #Enumerator;
#include "tessera/foundation/value/property_list.def"
#undef TESSERA_STYLE_PROPERTY
    case PropertyId::Count:
        return {};
    }
    return {};
}

[[nodiscard]] constexpr PropertyId property_id(std::string_view name) noexcept {
    std::size_t low = 0;
    std::size_t high = kPropertyCount;
    while (low < high) {
        const std::size_t middle = low + (high - low) / 2;
        const std::string_view probe = kPropertyTable[middle].name;
        if (probe == name) {
            return static_cast<PropertyId>(middle);
        }
        if (probe < name) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return PropertyId::Count;
}

// A property named in source, for readers on the frame path: a literal resolves to its id when the
// code is compiled, so no pass searches the table by name. A name built at run time does not
// convert; such a caller keeps the id it looked up.
struct PropertyRef {
    PropertyId id;

    // A name that is no property does not compile either: throwing is not a constant expression.
    consteval PropertyRef(const char* name) // NOLINT(google-explicit-constructor)
        : id(property_id(name)) {
        if (id == PropertyId::Count) {
            throw "not a style property";
        }
    }
    constexpr PropertyRef(PropertyId value) noexcept // NOLINT(google-explicit-constructor)
        : id(value) {}
};

} // namespace tessera::ui::style
