// SPDX-License-Identifier: MIT
//
// The typed prop values of one element instance (spec section 5.1 `PropertyBag`, schema-validated
// at update time). The bag owns name/value pairs - plain string_view keys with owned storage per
// the slice-1 brief (no interning; the array is tiny and lookups are linear). Building a bag
// allocates (the caller rebuilds it per update); the host borrows the bag for the `on_update` call
// and validates it against the manifest first: unknown or wrong-typed prop -> Error, absent
// required prop -> Error, absent optional prop -> its manifest default (materialized by
// `complete_with_defaults`). Color props are plain RGBA floats, never an RHI type.

#pragma once

#include "tessera/element/manifest.hpp"
#include "tessera/element/property_value.hpp"
#include "tessera/ui/boundary/error.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::element {

class PropertyBag {
public:
    PropertyBag() = default;

    // Set (or replace) one prop. The kind must agree with `expected` when the caller knows the
    // schema kind; the host re-checks against the manifest at update time regardless.
    void set(std::string name, PropertyValue value);
    void set_bool(std::string_view name, bool value);
    void set_int(std::string_view name, std::int64_t value);
    void set_float(std::string_view name, double value);
    void set_string(std::string_view name, std::string value);
    void set_color(std::string_view name, Vec4Value value);
    void set_vec2(std::string_view name, Vec2Value value);
    void set_vec3(std::string_view name, Vec3Value value);
    void set_vec4(std::string_view name, Vec4Value value);
    void set_mat4(std::string_view name, Mat4Value value);
    void set_resource(std::string_view name, std::uint64_t id);

    [[nodiscard]] const PropertyValue* find(std::string_view name) const;
    [[nodiscard]] bool contains(std::string_view name) const;
    [[nodiscard]] std::size_t size() const {
        return entries_.size();
    }
    [[nodiscard]] bool empty() const {
        return entries_.empty();
    }

    // Typed reads returning the zero value for the kind when the prop is absent or mistyped;
    // element code guards with `contains`/`find` when the distinction matters.
    [[nodiscard]] bool get_bool(std::string_view name) const;
    [[nodiscard]] std::int64_t get_int(std::string_view name) const;
    [[nodiscard]] double get_float(std::string_view name) const;
    [[nodiscard]] std::string get_string(std::string_view name) const;
    [[nodiscard]] Vec4Value get_color(std::string_view name) const;
    [[nodiscard]] Vec4Value get_vec4(std::string_view name) const;
    [[nodiscard]] Vec3Value get_vec3(std::string_view name) const;
    [[nodiscard]] Vec2Value get_vec2(std::string_view name) const;
    [[nodiscard]] Mat4Value get_mat4(std::string_view name) const;
    [[nodiscard]] std::uint64_t get_resource(std::string_view name) const;

    // Schema check (host update): every entry names a declared prop with the declared kind
    // (resource kinds accept the id value), float/int bounds hold, resource ids are nonzero, and
    // every required prop is present. Unknown name, wrong type, out-of-bounds and missing
    // required are each a named Error (`TESSERA_ELEMENT_PROP_*`).
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    validate(const ElementManifest& manifest) const;

    // Fill absent optional props from their manifest defaults so element code reads one value
    // source. Call after `validate` succeeds.
    void complete_with_defaults(const ElementManifest& manifest);

    // The raw entries, for the host's validation pass and snapshot rendering.
    [[nodiscard]] const std::vector<std::pair<std::string, PropertyValue>>& entries() const {
        return entries_;
    }

private:
    std::vector<std::pair<std::string, PropertyValue>> entries_;
};

} // namespace tessera::element
