// SPDX-License-Identifier: MIT
//
// The registry's initial values, shared by every computed style it computes (issue #735, slices E
// and F). See the header for why the table exists; this file is the lookup.

#include "tessera/ui/style/property_id.hpp"
#include "tessera/ui/style/property_registry.hpp"
#include "tessera/ui/style/style_defaults.hpp"
#include "typed_parse_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {
namespace {

// Open addressing needs a power-of-two capacity and a load factor below one half. The table is
// built once, so the probe count is not a build-time concern; only the read path is.
constexpr std::size_t kMinCapacity = 256;

std::size_t hash_name(std::string_view name) noexcept {
    // Eight bytes per multiply: this runs for every by-name style read that is not answered by the
    // delta (a probe per paint read), and a byte-at-a-time FNV over a 15-character name was
    // 6 percent of the cold frame. The table is built with the same function, so only quality
    // matters, and a multiply-xorshift mix is plenty for short lowercase names.
    constexpr std::uint64_t kMul = 0x9E3779B97F4A7C15ULL;
    std::uint64_t state = name.size() * kMul;
    const char* cursor = name.data();
    std::size_t left = name.size();
    while (left >= 8) {
        std::uint64_t word = 0;
        std::memcpy(&word, cursor, 8);
        state = (state ^ word) * kMul;
        state ^= state >> 29;
        cursor += 8;
        left -= 8;
    }
    if (left > 0) {
        std::uint64_t word = 0;
        std::memcpy(&word, cursor, left);
        state = (state ^ word) * kMul;
    }
    state ^= state >> 32;
    return static_cast<std::size_t>(state);
}

} // namespace

StyleDefaults::StyleDefaults(std::vector<StyleDefault> definitions) {
    // Sorted-name order is the id order, so an id is stable across builds and a reader can compare
    // ids instead of names.
    std::sort(
        definitions.begin(), definitions.end(),
        [](const StyleDefault& left, const StyleDefault& right) { return left.name < right.name; });

    slots_.reserve(definitions.size());
    for (const StyleDefault& definition : definitions) {
        slots_.push_back(Slot{std::string(definition.name), std::string(definition.initial)});
    }

    std::size_t capacity = kMinCapacity;
    while (capacity < slots_.size() * 2) {
        capacity *= 2;
    }
    index_.assign(capacity, {std::string_view{}, kNoId});
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const std::string_view name = slots_[i].name;
        std::size_t slot = hash_name(name) & (capacity - 1);
        while (index_[slot].second != kNoId) {
            slot = (slot + 1) & (capacity - 1);
        }
        index_[slot] = {name, static_cast<std::uint16_t>(i)};
    }
    canonical_ = slots_.size() == kPropertyCount;
    for (std::size_t i = 0; canonical_ && i < slots_.size(); ++i) {
        canonical_ = slots_[i].name == property_name(static_cast<PropertyId>(i)) &&
                     slots_[i].initial == kPropertyTable[i].initial;
    }
    typed_initials_.resize(slots_.size());
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        const PropertyId id = property_id(slots_[i].name);
        if (id == PropertyId::Count || slots_[i].initial.empty()) {
            continue;
        }
        if (const auto typed =
                detail::parse_typed_default_value(id, slots_[i].initial, typed_tables_)) {
            typed_initials_[i] = *typed;
        }
    }
}

std::uint16_t StyleDefaults::id(std::string_view name) const {
    if (index_.empty()) {
        return kNoId;
    }
    const std::size_t mask = index_.size() - 1;
    std::size_t slot = hash_name(name) & mask;
    for (;;) {
        const auto& [key, value] = index_[slot];
        if (value == kNoId) {
            return kNoId;
        }
        if (key == name) {
            return value;
        }
        slot = (slot + 1) & mask;
    }
}

std::string_view StyleDefaults::name_of(std::uint16_t id) const {
    return id < slots_.size() ? slots_[id].name : std::string_view{};
}

const std::string* StyleDefaults::initial_of(std::uint16_t id) const {
    if (id >= slots_.size()) {
        return nullptr;
    }
    const std::string& initial = slots_[id].initial;
    // An empty initial value means "absent until declared", not "the empty string": the animation
    // and transition names must not appear in a computed style until a rule sets them.
    return initial.empty() ? nullptr : &initial;
}

const ComputedValue* StyleDefaults::typed_initial_of(std::uint16_t id) const noexcept {
    if (id >= typed_initials_.size() || typed_initials_[id].tag == ValueTag::None) {
        return nullptr;
    }
    return &typed_initials_[id];
}

const std::string* StyleDefaults::find(std::string_view name) const {
    return initial_of(id(name));
}

void PropertyRegistry::build_defaults() {
    std::vector<StyleDefault> definitions;
    definitions.reserve(properties_.size());
    for (const auto& [name, info] : properties_) {
        definitions.push_back(StyleDefault{name, info.initial, info.inherited});
    }
    defaults_ = std::make_shared<const StyleDefaults>(std::move(definitions));
}

} // namespace tessera::ui::style
