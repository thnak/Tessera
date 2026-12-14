// SPDX-License-Identifier: MIT
//
// One typed value of a custom-element manifest (docs/specs/custom-elements-v1.md section 3), plus
// the payload type of a custom event field (section 8). The enum spellings are the manifest's own
// type names, so a runtime manifest built from the compiler reader's parsed table (slice 6) maps
// name -> kind without a second spelling table. `mat4` is stored column-major, matching the RHI's
// matrix layout and the shader manifest convention. `color` is plain RGBA floats here - no RHI
// type in a public element header (slice 1 CPU core); the render slice converts at the boundary.
// The three resource kinds (`texture`, `buffer`, `node`) are stored as opaque nonzero ids: slice 1
// has no resource cache or scene node to borrow, so the id is the whole value; the schema
// validation in manifest.hpp rejects a zero id for these kinds.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::element {

enum class PropType : std::uint8_t {
    Bool,
    Int,
    Float,
    String,
    Color,
    Vec2,
    Vec3,
    Vec4,
    Mat4,
    Texture,
    Buffer,
    Node,
};

// The manifest spelling of a prop type (`bool`, `float`, `vec3`, ...); empty for no kind.
[[nodiscard]] std::string_view prop_type_name(PropType kind);

// The kind named by a manifest spelling, or `nullopt` if it is not a spec prop type.
[[nodiscard]] std::optional<PropType> prop_type_from_name(std::string_view name);

using Vec2Value = std::array<float, 2>;
using Vec3Value = std::array<float, 3>;
using Vec4Value = std::array<float, 4>;
using Mat4Value = std::array<float, 16>;

// One typed manifest value. A `std::variant` over the prop kinds: the alternative index is the
// type, so a wrong-type read is a check, not a reinterpret_cast. The resource alternative is one
// shared `std::uint64_t` id for `texture`/`buffer`/`node` - the kind lives on the schema side.
struct PropertyValue {
    using Storage = std::variant<bool, std::int64_t, double, std::string, Vec4Value, Vec2Value,
                                 Vec3Value, Mat4Value, std::uint64_t>;

    static PropertyValue boolean(bool value);
    static PropertyValue integer(std::int64_t value);
    static PropertyValue floating(double value);
    static PropertyValue text(std::string value);
    static PropertyValue color(Vec4Value value);
    static PropertyValue vec2(Vec2Value value);
    static PropertyValue vec3(Vec3Value value);
    static PropertyValue vec4(Vec4Value value);
    static PropertyValue mat4(Mat4Value value);
    static PropertyValue resource(std::uint64_t id);

    [[nodiscard]] PropType kind() const;
    [[nodiscard]] const Storage& storage() const {
        return storage_;
    }

    // Typed reads matching `kind()`; an empty optional on a kind mismatch (never throws).
    [[nodiscard]] std::optional<bool> as_bool() const;
    [[nodiscard]] std::optional<std::int64_t> as_int() const;
    [[nodiscard]] std::optional<double> as_float() const;
    [[nodiscard]] std::optional<std::string_view> as_string() const;
    [[nodiscard]] std::optional<Vec4Value> as_color() const;
    [[nodiscard]] std::optional<Vec2Value> as_vec2() const;
    [[nodiscard]] std::optional<Vec3Value> as_vec3() const;
    [[nodiscard]] std::optional<Vec4Value> as_vec4() const;
    [[nodiscard]] std::optional<Mat4Value> as_mat4() const;
    [[nodiscard]] std::optional<std::uint64_t> as_resource() const;

    // The value zeroed for `kind` (`false`, `0`, all-zero vectors, the empty string).
    [[nodiscard]] static PropertyValue zero(PropType kind);

private:
    explicit PropertyValue(Storage storage)
        : storage_(std::move(storage)) {}

    Storage storage_;
};

} // namespace tessera::element
