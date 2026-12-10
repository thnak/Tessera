// SPDX-License-Identifier: MIT

// Type records, DOM types and the style table of the shared schema (docs/specs/jsx-intrinsics-v1),
// split from schema_tests.cpp.

#include "tessera/testing/err_stream.hpp"
#include "tessera/schema/intrinsics.hpp"
#include "tessera/schema/style.hpp"

#include <algorithm>
#include <string_view>

namespace {

namespace schema = tessera::schema;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void test_types_and_dom_types() {
    const schema::TypeRecord* change = schema::find_type_record("TextChangeEvent");
    check(change != nullptr && change->primary == "value" && change->fields.size() == 2,
          "TextChangeEvent has the value primary member");
    check(schema::find_type_record("TextTarget") != nullptr, "TextTarget exists");
    check(schema::find_type_record("FocusEvent") != nullptr &&
              schema::find_type_record("FocusEvent")->fields.empty(),
          "FocusEvent has no fields");
    check(schema::find_type_record("nosuch") == nullptr, "an unknown record is not found");
    for (const schema::TypeRecord& record : schema::type_records()) {
        check(!record.name.empty(), "a record has a name");
        for (const schema::TypeField& field : record.fields) {
            check(!field.name.empty() && !field.type.empty(), "a record field is named and typed");
        }
        if (!record.primary.empty()) {
            check(std::any_of(
                      record.fields.begin(), record.fields.end(),
                      [&](const schema::TypeField& field) { return field.name == record.primary; }),
                  "the primary member is a field of the record");
        }
    }
    const schema::DomType* div = schema::find_dom_type("HTMLDivElement");
    check(div != nullptr && div->target == "View", "HTMLDivElement resolves to View");
    check(schema::find_dom_type("HTMLInputElement") != nullptr, "HTMLInputElement exists");
    for (const schema::DomType& type : schema::dom_types()) {
        check(schema::find_element(type.target) != nullptr, "a DOM type targets an intrinsic");
    }
}

void test_style_table() {
    const schema::StyleProperty* width = schema::find_style_property("width");
    check(width != nullptr && width->kind == schema::StyleKind::Length,
          "width is a length property");
    check(schema::find_style_property("opacity")->kind == schema::StyleKind::Number,
          "opacity is a unitless number");
    check(schema::find_style_property("line-height")->kind == schema::StyleKind::Number,
          "line-height is unitless when written as a number");
    check(schema::find_style_property("color")->kind == schema::StyleKind::Color,
          "color is a color");
    check(schema::find_style_property("display")->kind == schema::StyleKind::Keyword,
          "display is a keyword");
    check(schema::find_style_property("font-family")->kind == schema::StyleKind::List,
          "font-family is a list");
    check(schema::find_style_property("border-shadow") == nullptr,
          "an unknown style property is not found");
    for (const schema::StyleProperty& property : schema::style_properties()) {
        check(!property.name.empty(), "a style row has a name");
    }
}

} // namespace

int main() {
    test_types_and_dom_types();
    test_style_table();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "schema types tests passed\n";
    return 0;
}
