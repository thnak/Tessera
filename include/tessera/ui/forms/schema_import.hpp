// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/forms/form_model.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::forms {

// zod-subset schema import (ADR-107, docs/specs/forms-and-validation-v1.md section 10). The
// importer reads the *text* of a `z.object({...})` expression and maps the primitives onto the
// existing rule matrix; it never evaluates JavaScript and never calls into a runtime. Whatever the
// matrix cannot express is dropped with a diagnostic (the rule is never silently kept as a no-op),
// so a port author sees exactly which constraint now exists only on the server.

enum class SchemaDiagnosticSeverity : std::uint8_t {
    Warning, // a rule was approximated or dropped; the import is still usable
    Error,   // the text is not in the subset; the import is partial
};

struct SchemaDiagnostic {
    SchemaDiagnosticSeverity severity = SchemaDiagnosticSeverity::Warning;
    std::string path;    // dotted field path, "" for the schema itself
    std::string code;    // stable: syntax, unsupported_base, unsupported_method, unsupported_regex,
                         // non_integer_bound, float_number, rule_cap, pattern_too_long, ...
    std::string message; // short human text
};

// One imported field. `rules` are the final rule-matrix records in a deterministic order; rules
// that need to skip an empty optional value, rename their code or carry a schema message are
// Custom closures that delegate to the matrix rule.
struct SchemaField {
    std::string name; // dotted path for nested objects (billing.zip)
    FormValue initial;
    bool optional = false;
    bool numeric = false; // z.number(): the value is a numeric string checked by NumericRange
    std::vector<SyncRule> rules;
};

// `z.object({...}).refine((d) => d.a === d.b, { path: ["b"] })`: field `field` must equal `other`.
struct SchemaEquality {
    std::string field;
    std::string other;
};

// `z.array(...)`: a field array whose element columns are the element object's keys (a primitive
// element is the single column "value").
struct SchemaArray {
    std::string name;
    std::vector<SchemaField> columns;
    std::vector<SchemaEquality> equalities;
    std::size_t min_rows = 0;
    std::size_t max_rows = 0; // 0 = unbounded by the schema (the FieldArray cap still applies)
};

struct SchemaImport {
    std::vector<SchemaField> fields;
    std::vector<SchemaEquality> equalities;
    std::vector<SchemaArray> arrays;
    std::vector<SchemaDiagnostic> diagnostics;

    // False when any Error diagnostic exists (syntax outside the subset).
    [[nodiscard]] bool ok() const;
    [[nodiscard]] const SchemaField* find(std::string_view name) const;
};

[[nodiscard]] SchemaImport import_zod_schema(std::string_view source);

// Adds `fields` and their rules (and `equalities`) to `form` in declaration order. Returns false
// when a cap (fields, rules per field, pattern bytes) or an unknown equality target rejects an
// add; the form may then be partially populated, so callers treat false as a build-time error.
bool apply_schema_fields(Form& form, std::span<const SchemaField> fields,
                         std::span<const SchemaEquality> equalities);

// Convenience for the top-level fields of an import (arrays are applied through FieldArray).
bool apply_schema(Form& form, const SchemaImport& schema);

} // namespace tessera::ui::forms
