// SPDX-License-Identifier: MIT
//
// The in-progress state of one z.* chain and the method handlers that fold it into a SchemaField
// (ADR-107). The parser (schema_import.cpp) walks the text; these functions decide the mapping.

#pragma once

#include "schema_cursor.hpp"
#include "tessera/ui/forms/schema_import.hpp"

#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::forms::detail {

using Diags = std::vector<SchemaDiagnostic>;

constexpr std::size_t kMaxEnumValues = 32;

enum class Base : std::uint8_t { String, Number, Bool, Enum, Object, Array, Skipped };

// A rule before optional/message wrapping.
struct RuleRecipe {
    SyncRule rule;
    std::string code;
    std::string message;
    bool skip_if_optional_only = false; // dropped entirely for optional fields (Required)
};

struct Pending {
    Base base = Base::Skipped;
    SchemaField field;
    SchemaArray array;
    std::vector<RuleRecipe> recipes;
    std::vector<std::string> enum_values;
    std::string enum_message;
    bool numeric_int = false;
    std::optional<double> num_min;
    std::optional<double> num_max;
    bool num_min_open = false; // `gt`
    bool num_max_open = false; // `lt`
    std::string num_message;
};

void start_primitive(Diags& out, Pending& p, const std::string& name, const std::vector<Arg>& args);
void apply_method(Diags& out, Pending& p, const std::string& method, const std::vector<Arg>& args,
                  const std::string& path);
// Folds the recipes into SchemaField rules and appends the field/array to the sink.
void finalize(Diags& out, Pending& p, const std::string& path, std::vector<SchemaField>* fields,
              std::vector<SchemaArray>* arrays);

} // namespace tessera::ui::forms::detail
