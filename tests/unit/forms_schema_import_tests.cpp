// SPDX-License-Identifier: MIT
//
// zod-subset import (ADR-107): primitive rules map onto the rule matrix, unsupported constructs are
// dropped with diagnostics (never silently), optional fields skip empty values, and the imported
// rules evaluate through a real Form.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/schema_import.hpp"

#include <string>
#include <string_view>

namespace {

using namespace tessera::ui::forms;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "forms_schema_import: FAIL " << name << "\n";
        ++failures;
    }
}

bool has_diag(const SchemaImport& schema, std::string_view code, std::string_view path = {}) {
    for (const SchemaDiagnostic& d : schema.diagnostics) {
        if (d.code == code && (path.empty() || d.path == path)) {
            return true;
        }
    }
    return false;
}

std::string first_code(const Form& form, std::string_view name) {
    const FieldState* field = form.field(name);
    return field != nullptr && !field->issues.empty() ? field->issues.front().code : std::string();
}

constexpr std::string_view kSignup = R"(z.object({
  // a comment
  name: z.string().min(1, "Name is required").max(20),
  email: z.string().email(),
  age: z.coerce.number().int().min(18).max(120),
  role: z.enum(["admin", "user"]),
  agree: z.literal(true),
  nick: z.string().min(3).optional(),
  zip: z.string().regex(/^\d+$/),
  code: z.string().regex(/^AB-.*$/, "Bad code"),
  billing: z.object({ city: z.string().min(2) }),
  password: z.string().min(8),
  confirm: z.string(),
}).refine((d) => d.password === d.confirm, { message: "no match", path: ["confirm"] }))";

void test_structure_and_diagnostics() {
    const SchemaImport schema = import_zod_schema(kSignup);
    check(schema.ok(), "the signup schema imports without errors");
    check(schema.fields.size() == 11,
          "eleven fields in declaration order incl. nested billing.city");
    check(schema.fields[0].name == "name" && schema.fields[8].name == "billing.city",
          "nested object keys become dotted paths");
    check(schema.find("agree") != nullptr &&
              schema.find("agree")->initial.kind == FormValueKind::Bool,
          "z.literal(true) is a bool field");
    check(has_diag(schema, "unsupported_regex", "zip"),
          "\\d in a regex is dropped with a diagnostic");
    check(!has_diag(schema, "unsupported_regex", "code"), "an anchored glob-able regex is kept");
    check(schema.equalities.size() == 1 && schema.equalities[0].field == "confirm" &&
              schema.equalities[0].other == "password",
          "refine(p.a === p.b) becomes an equality");
    check(schema.find("zip")->rules.empty(), "the dropped regex leaves no no-op rule behind");
}

void test_rules_through_a_form() {
    const SchemaImport schema = import_zod_schema(kSignup);
    FormConfig config;
    config.require_touched_for_submit = false;
    Form form(config);
    check(apply_schema(form, schema), "the schema applies to a form");
    const auto set = [&](std::string_view name, std::string_view value) {
        return form.set_value(*form.find_field(name), FormValue::from_string(value));
    };
    check(form.validate_all(false) == false, "an empty form is invalid");
    check(first_code(form, "name") == "required", "min(1) is the Required rule");
    check(form.field("name")->issues.front().message == "Name is required",
          "the schema message is carried");
    set("name", "Ada");
    check(form.field("name")->state == ValidationState::Valid, "a value satisfies it");
    set("name", "this name is far too long");
    check(first_code(form, "name") == "max_length", "max(n) is MaxLength");
    set("email", "nope");
    check(first_code(form, "email") == "email", "email() is a glob with the email code");
    set("email", "a@b.co");
    check(form.field("email")->state == ValidationState::Valid, "a plausible email passes");
    set("age", "17");
    check(first_code(form, "age") == "numeric_range", "number min/max is NumericRange");
    set("age", "x");
    check(first_code(form, "age") == "not_numeric", "a non-number is not_numeric");
    set("age", "30");
    check(form.field("age")->state == ValidationState::Valid, "a number in range passes");
    set("role", "root");
    check(first_code(form, "role") == "enum", "enum rejects unknown options");
    set("role", "user");
    check(form.field("role")->state == ValidationState::Valid, "enum accepts a member");
    form.set_value(*form.find_field("agree"), FormValue::from_bool(true));
    check(form.field("agree")->state == ValidationState::Valid, "literal(true) accepts true");
    set("nick", "");
    check(form.field("nick")->state == ValidationState::Valid, "an optional field skips empty");
    set("nick", "ab");
    check(first_code(form, "nick") == "min_length", "but still checks a present value");
    set("code", "AB-12");
    check(form.field("code")->state == ValidationState::Valid, "regex ^AB-.*$ passes AB-12");
    set("code", "XY-12");
    check(form.field("code")->issues.front().message == "Bad code", "regex message is carried");
    set("password", "hunter22");
    set("confirm", "hunter2x");
    check(first_code(form, "confirm") == "equal_to", "the refine equality lands on confirm");
    set("confirm", "hunter22");
    check(form.field("confirm")->state == ValidationState::Valid, "and clears when equal");
}

void test_ranges_and_numbers() {
    const SchemaImport schema =
        import_zod_schema("z.object({ a: z.number().int().gt(0).lt(10), b: z.number().positive(), "
                          "c: z.number().min(1.5), d: z.number().int().optional() })");
    check(schema.ok(), "number schema imports");
    Form form;
    apply_schema(form, schema);
    const auto set = [&](std::string_view name, std::string_view value) {
        form.set_value(*form.find_field(name), FormValue::from_string(value));
    };
    set("a", "0");
    check(form.field("a")->state == ValidationState::Invalid, "gt(0) excludes 0");
    set("a", "9");
    check(form.field("a")->state == ValidationState::Valid, "lt(10) includes 9");
    set("a", "10");
    check(form.field("a")->state == ValidationState::Invalid, "lt(10) excludes 10");
    set("b", "0");
    check(form.field("b")->state == ValidationState::Invalid, "positive() excludes 0");
    set("b", "0.25");
    check(form.field("b")->state == ValidationState::Valid, "and takes a fraction");
    set("c", "1.4");
    check(form.field("c")->state == ValidationState::Invalid, "min(1.5) refuses 1.4");
    set("c", "1.5");
    check(form.field("c")->state == ValidationState::Valid, "and includes 1.5");
    set("c", "1e3");
    check(form.field("c")->state == ValidationState::Invalid, "an exponent is not a form number");
    check(schema.diagnostics.empty(), "nothing is dropped");
    const SchemaImport rounded =
        import_zod_schema("z.object({ n: z.number().int().min(1.5).lt(4.5) })");
    Form ints;
    apply_schema(ints, rounded);
    const auto n = [&ints](std::string_view value) {
        ints.set_value(*ints.find_field("n"), FormValue::from_string(value));
        return ints.field("n")->state == ValidationState::Valid;
    };
    check(!n("1") && n("2") && n("4") && !n("5"), "int bounds round inward");
    set("d", "");
    check(form.field("d")->state == ValidationState::Valid, "an optional number skips empty");
}

void test_unsupported_and_errors() {
    const SchemaImport schema = import_zod_schema(
        "z.object({ when: z.date(), u: z.union([z.string(), z.number()]), "
        "s: z.string().min(2).superRefine((v, c) => {}), t: z.string().cuid() })");
    check(schema.ok(), "unsupported builders are warnings, not errors");
    check(has_diag(schema, "unsupported_base", "when") && has_diag(schema, "unsupported_base", "u"),
          "unsupported bases are reported");
    check(has_diag(schema, "unsupported_method", "s"), "superRefine is reported");
    check(has_diag(schema, "unsupported_method", "t"), "an unknown string method is reported");
    check(schema.find("when") == nullptr && schema.find("s") != nullptr,
          "a skipped base adds no field; a dropped rule keeps the field");
    const SchemaImport broken = import_zod_schema("z.object({ a: z.string(");
    check(!broken.ok() && has_diag(broken, "syntax"), "truncated input is a syntax error");
    check(!import_zod_schema("42").ok(), "non-zod text is a syntax error");
    check(!import_zod_schema("").ok(), "empty text is a syntax error");
    std::string deep = "z.object({ a: ";
    for (int i = 0; i < 12; ++i) {
        deep += "z.object({ a: ";
    }
    check(!import_zod_schema(deep).ok(), "absurd nesting is bounded, not recursed");
}

void test_arrays_and_determinism() {
    const SchemaImport schema = import_zod_schema(
        "z.object({ items: z.array(z.object({ sku: z.string().min(1), qty: z.number().int() }))"
        ".min(1).max(3), tags: z.array(z.string()) })");
    check(schema.ok() && schema.arrays.size() == 2 && schema.fields.empty(), "arrays are separate");
    check(schema.arrays[0].name == "items" && schema.arrays[0].min_rows == 1 &&
              schema.arrays[0].max_rows == 3 && schema.arrays[0].columns.size() == 2,
          "array bounds and columns import");
    check(schema.arrays[1].columns.size() == 1 && schema.arrays[1].columns[0].name == "value",
          "a primitive element is the single column value");
    const SchemaImport again = import_zod_schema(kSignup);
    const SchemaImport once = import_zod_schema(kSignup);
    check(again.fields.size() == once.fields.size() &&
              again.diagnostics.size() == once.diagnostics.size(),
          "import is deterministic");
}

void test_rule_cap() {
    const SchemaImport schema =
        import_zod_schema("z.object({ a: z.string().min(2).max(9).startsWith(\"a\").endsWith(\"b\")"
                          ".includes(\"c\").email().url().uuid().regex(/^x.*$/) })");
    check(schema.find("a")->rules.size() == 8 && has_diag(schema, "rule_cap", "a"),
          "more than eight rules is capped with a diagnostic");
}

} // namespace

int main() {
    test_structure_and_diagnostics();
    test_rules_through_a_form();
    test_ranges_and_numbers();
    test_unsupported_and_errors();
    test_arrays_and_determinism();
    test_rule_cap();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "forms_schema_import: ok\n";
    return 0;
}
