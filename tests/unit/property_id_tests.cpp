// SPDX-License-Identifier: MIT
//
// The canonical property table (ADR-085 slice 1): the registry accepts exactly the longhands of
// `property_list.def`, `StyleDefaults` ids are `PropertyId` values, initial values and inheritance
// match the table, and the name to id lookup works at compile time.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/property_id.hpp"
#include "tessera/ui/style/property_registry.hpp"
#include "tessera/ui/style/style_defaults.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "property_id: " << message << "\n";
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
                tessera::testing::err() << "  not in the table: " << name << "\n";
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
            tessera::testing::err() << "  at " << name << "\n";
            return false;
        }
    }
    return true;
}

// `find(PropertyId)` answers exactly what `find(name)` does: for a style over the registry's
// defaults (the id-indexed fast path), for a style that holds its own entry, and for a style over a
// table that is not the canonical one (the fallback that must not trust the ids).
bool find_by_id_matches_find_by_name() {
    const PropertyRegistry registry;
    ComputedStyle style = registry.initial_style();
    style.set("width", "12px");
    for (std::size_t i = 0; i < kPropertyCount; ++i) {
        const PropertyId id = static_cast<PropertyId>(i);
        const auto by_id = style.find(id);
        const auto by_name = style.find(property_name(id));
        if (!expect((!by_id && !by_name) || (by_id && by_name && *by_id == *by_name),
                    "find by id equals find by name")) {
            tessera::testing::err() << "  at " << property_name(id) << "\n";
            return false;
        }
    }
    ComputedStyle foreign;
    foreign.attach_defaults(std::make_shared<const StyleDefaults>(std::vector<StyleDefault>{
        {"zzz", "1", false}, {"display", "flex", false}, {"width", "7px", false}}));
    const std::string_view display = *foreign.find(PropertyId::Display);
    return expect(!foreign.defaults()->canonical(), "a hand-made table is not canonical") &&
           expect(display == "flex", "a foreign table is read by name, not by id") &&
           expect(*foreign.find(PropertyId::Width) == "7px", "the foreign default for width") &&
           expect(foreign.find(PropertyId::Height) == nullptr, "no default, no value") &&
           expect(registry.defaults()->canonical(), "the registry's table is canonical");
}

// The by-id index is built on first read and must follow every later write: a read before a write
// must not leave a stale position behind, and a copy that is written must not disturb the original.
bool id_index_follows_writes() {
    const PropertyRegistry registry;
    ComputedStyle style = registry.initial_style();
    style.set("width", "12px");
    bool ok = expect(*style.find(PropertyId::Width) == "12px", "the first read sees the entry");
    style.set("height", "30px"); // inserts before width in sorted order: every position shifts
    style.set("width", "14px");
    ok = expect(*style.find(PropertyId::Height) == "30px", "a later insert is found") && ok;
    ok = expect(*style.find(PropertyId::Width) == "14px", "a later overwrite is found") && ok;
    const ComputedStyle copy = style;
    ComputedStyle changed = style;
    changed.set("margin-top", "3px");
    ok = expect(*changed.find(PropertyId::MarginTop) == "3px", "the written copy sees its entry") &&
         ok;
    ok = expect(*copy.find(PropertyId::MarginTop) != "3px", "the original does not see it") && ok;
    ok = expect(*copy.find(PropertyId::Height) == "30px" &&
                    *changed.find(PropertyId::Height) == "30px",
                "both still see the shared entries") &&
         ok;
    return ok;
}

} // namespace

int main() {
    if (!find_by_id_matches_find_by_name() || !id_index_follows_writes()) {
        return 1;
    }
    if (!registry_matches_table()) {
        return 1;
    }
    tessera::testing::out() << "property_id: ok\n";
    return 0;
}
