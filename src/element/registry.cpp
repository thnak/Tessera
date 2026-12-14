// SPDX-License-Identifier: MIT
//
// Compile-time id -> factory table (spec section 2); see registry.hpp.

#include "tessera/element/registry.hpp"

#include <utility>

namespace tessera::element {

bool ElementRegistry::register_element(std::string id, ElementFactory factory) {
    if (factory == nullptr || id.empty()) {
        return false;
    }
    for (const auto& [existing, existing_factory] : entries_) {
        (void)existing_factory;
        if (existing == id) {
            return false;
        }
    }
    entries_.emplace_back(std::move(id), factory);
    return true;
}

ElementFactory ElementRegistry::find(std::string_view id) const {
    for (const auto& [existing, factory] : entries_) {
        if (existing == id) {
            return factory;
        }
    }
    return nullptr;
}

bool ElementRegistry::contains(std::string_view id) const {
    return find(id) != nullptr;
}

std::vector<std::string> ElementRegistry::ids() const {
    std::vector<std::string> out;
    out.reserve(entries_.size());
    for (const auto& [id, factory] : entries_) {
        (void)factory;
        out.push_back(id);
    }
    return out;
}

} // namespace tessera::element
