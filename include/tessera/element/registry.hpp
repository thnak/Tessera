// SPDX-License-Identifier: MIT
//
// The compile-time element registry (spec section 2 `generated/elements.g.cpp`, handwritten in
// slice 1): manifest id -> factory. No dynamic loading, no global singleton (init-order hazards
// are the caller's to avoid by owning one instance and handing it to the host). A factory is a
// plain function pointer, so captureless lambdas and the generated table's `&make_<Class>` entries
// register alike. Duplicate ids are rejected and the registry is left unchanged; lookup of an
// unknown id yields `nullptr` (the host turns that into a named `Error`).

#pragma once

#include "tessera/element/custom_element.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::element {

using ElementFactory = std::unique_ptr<CustomElement> (*)();

class ElementRegistry {
public:
    ElementRegistry() = default;

    ElementRegistry(const ElementRegistry&) = delete;
    ElementRegistry& operator=(const ElementRegistry&) = delete;

    // Register `factory` under `id`. Returns false (registry unchanged) when the id is already
    // registered or the factory is null.
    bool register_element(std::string id, ElementFactory factory);

    [[nodiscard]] ElementFactory find(std::string_view id) const;
    [[nodiscard]] bool contains(std::string_view id) const;
    [[nodiscard]] std::size_t size() const {
        return entries_.size();
    }

    // Registered ids in registration order (diagnostics/tests).
    [[nodiscard]] std::vector<std::string> ids() const;

private:
    std::vector<std::pair<std::string, ElementFactory>> entries_;
};

} // namespace tessera::element
