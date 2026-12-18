// SPDX-License-Identifier: MIT

#pragma once

#include "elements_manifest.hpp"
#include "tessera/harness/json_value.hpp"

#include <expected>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

// Internal seam of the elements manifest reader (slice 6): the readers are split by field group so
// every translation unit stays under the size limit. `elements_manifest.cpp` owns the top-level
// document walk and `elements.d.ts`; `elements_manifest_props.cpp` owns props/events/defaults;
// `elements_manifest_sections.cpp` owns the remaining manifest sections; and
// `elements_registry_writer.cpp` owns the generated registry text.
namespace tessera::compiler::codegen::cli::internal {

[[nodiscard]] ElementsError fail(std::string code, std::string text);

[[nodiscard]] std::string_view type_name_only(std::string_view type);
[[nodiscard]] bool is_payload_type(std::string_view type);
[[nodiscard]] bool is_prop_type(std::string_view type);

[[nodiscard]] std::expected<std::string, ElementsError>
required_string(const tessera::harness::JsonValue& object, std::string_view key,
                const std::string& where);
[[nodiscard]] std::expected<std::string, ElementsError>
optional_string(const tessera::harness::JsonValue& object, std::string_view key,
                const std::string& where);
[[nodiscard]] std::expected<bool, ElementsError>
optional_bool(const tessera::harness::JsonValue& object, std::string_view key,
              const std::string& where, bool fallback);
// Rejects an unknown member of a closed manifest object: a misspelled field must not be silently
// ignored (spec section 12).
[[nodiscard]] std::optional<ElementsError>
reject_unknown(const tessera::harness::JsonValue& object,
               std::initializer_list<std::string_view> allowed, const std::string& where);

[[nodiscard]] std::expected<ElementProp, ElementsError>
read_prop(const tessera::harness::JsonValue& prop, const std::string& where);
[[nodiscard]] std::expected<ElementEvent, ElementsError>
read_event(const tessera::harness::JsonValue& node, const std::string& where);

[[nodiscard]] std::expected<void, ElementsError>
read_semantics(const tessera::harness::JsonValue& node, ElementEntry& entry,
               const std::string& where);
[[nodiscard]] std::expected<void, ElementsError>
read_pipeline(const tessera::harness::JsonValue& node, ElementEntry& entry,
              const std::string& where);
[[nodiscard]] std::expected<void, ElementsError>
read_render(const tessera::harness::JsonValue& node, ElementEntry& entry, const std::string& where);
[[nodiscard]] std::expected<void, ElementsError>
read_test(const tessera::harness::JsonValue& node, ElementEntry& entry, const std::string& where);
[[nodiscard]] std::expected<void, ElementsError>
read_input(const tessera::harness::JsonValue& node, ElementEntry& entry, const std::string& where);
[[nodiscard]] std::expected<void, ElementsError>
read_platforms(const tessera::harness::JsonValue& node, ElementEntry& entry,
               const std::string& where);

[[nodiscard]] std::expected<ElementEntry, ElementsError>
read_element_entry(const tessera::harness::JsonValue& node, const std::string& where);

// The C++ spelling of a double/float used by generated manifests and default values: shortest
// round-trip text, locale-independent, never a bare integer for a floating value.
[[nodiscard]] std::string cpp_double_literal(double value);
[[nodiscard]] std::string cpp_float_literal(float value);

} // namespace tessera::compiler::codegen::cli::internal
