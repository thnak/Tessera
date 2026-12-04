// SPDX-License-Identifier: MIT
//
// The canonical property table (ADR-085 slice 1): the registry accepts exactly the longhands of
// `property_list.def`, `StyleDefaults` ids are `PropertyId` values, initial values and inheritance
// match the table, and the name to id lookup works at compile time.

#include "tessera/ui/style/property_id.hpp"
#include "tessera/ui/style/property_registry.hpp"
#include "tessera/ui/style/style_defaults.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "property_id: " << message << "\n";
    }
    return condition;
}

static_assert(property_id("display") == PropertyId::Display);
static_assert(property_id("-webkit-backdrop-filter") == PropertyId::WebkitBackdropFilter);
static_assert(property_id("margin") == PropertyId::Count, "a shorthand is not a longhand");
static_assert(property_id("--accent") == PropertyId::Count, "a custom property has no id");
static_assert(property_name(PropertyId::ZIndex) == "z-index");

bool registry_matches_table() {
    const PropertyRegistry registry;
    std::vector<std::string_view> names = registry.longhand_names();
    std::vector<std::string_view> table;
    for (const PropertyDef& def : kPropertyTable) {
        table.emplace_back(def.name);
    }
    if (!expect(names.size() == kPropertyCount,
                "the registry holds exactly the table's longhands")) {
        for (std::string_view name : names) {
            if (property_id(name) == PropertyId::Count) {
                std::cerr << "  not in the table: " << name << "\n";
            }
        }
        return false;
    }
    if (!expect(names == table, "same names in the same (sorted) order")) {
        return false;
    }
    const StyleDefaults& defaults = *registry.defaults();
    for (std::size_t i = 0; i < kPropertyCount; ++i) {
        const PropertyId id = static_cast<PropertyId>(i);
        const std::string_view name = property_name(id);
        const PropertyInfo* info = registry.find(name);
        if (!expect(defaults.id(name) == static_cast<std::uint16_t>(i),
                    "defaults id is the PropertyId") ||
            !expect(info != nullptr && info->initial == kPropertyTable[i].initial &&
                        info->inherited == kPropertyTable[i].inherited,
                    "initial value and inheritance come from the table") ||
            !expect(property_id(name) == id, "name to id round trips")) {
            std::cerr << "  at " << name << "\n";
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    if (!registry_matches_table()) {
        return 1;
    }
    std::cout << "property_id: ok\n";
    return 0;
}
