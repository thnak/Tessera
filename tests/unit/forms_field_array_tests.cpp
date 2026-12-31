// SPDX-License-Identifier: MIT
//
// useFieldArray model (ADR-107): stable row keys across insert/remove/move, per-row validation,
// min/max rows, dirty against the committed baseline, reset(values) with fresh keys.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/field_array.hpp"

#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::forms;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "forms_field_array: FAIL " << name << "\n";
        ++failures;
    }
}

SchemaArray items_schema() {
    const SchemaImport schema =
        import_zod_schema("z.object({ items: z.array(z.object({ sku: z.string().min(1), qty: "
                          "z.number().int().min(1) }))"
                          ".min(1).max(3) })");
    return schema.arrays.front();
}

std::vector<FormValue> row_values(std::string_view sku, std::string_view qty) {
    return {FormValue::from_string(sku), FormValue::from_string(qty)};
}

void test_keys_survive_reordering() {
    FieldArray array(items_schema());
    const auto a = array.append(row_values("A", "1"));
    const auto b = array.append(row_values("B", "2"));
    const auto c = array.append(row_values("C", "3"));
    check(a && b && c && array.size() == 3, "three rows appended");
    check(!array.append(row_values("D", "4")).has_value(), "the schema max_rows caps the array");
    array.set_value(1, "sku", FormValue::from_string("B2"));
    check(array.move(1, 0), "move succeeds");
    check(array.key_at(0) == *b && array.key_at(1) == *a, "keys follow the rows");
    check(array.row(0)->field("sku")->value.text == "B2" && array.row(0)->field("sku")->dirty,
          "row state (value, dirty) moves with the key");
    check(array.remove_key(*a) && array.size() == 2, "remove by key");
    check(*array.index_of(*c) == 1 && !array.index_of(*a).has_value(), "later rows keep identity");
    const auto d = array.insert(1, row_values("D", "4"));
    check(d && *d != *a && *d != *b && *d != *c,
          "inserted rows get a fresh key, never a reused one");
    check(array.swap(0, 2) && array.key_at(0) == *c, "swap exchanges rows");
    check(!array.move(0, 9) && !array.remove(9) && !array.swap(0, 9), "out of range is rejected");
    check(array.path(2, "sku") == "items[2].sku", "paths use the current index");
}

void test_validation_and_bounds() {
    FieldArray array(items_schema());
    check(array.array_issue() == ArrayIssue::TooFew && !array.valid(), "min_rows 1 starts invalid");
    array.append();
    check(array.array_issue() == ArrayIssue::None, "a row satisfies min_rows");
    check(!array.validate_all(), "an empty row fails its column rules");
    check(array.row(0)->field("sku")->issues.front().code == "required", "per-row rule issues");
    array.set_value(0, "sku", FormValue::from_string("X"));
    array.set_value(0, "qty", FormValue::from_string("2"));
    check(array.validate_all() && array.valid(), "a filled row validates");
    const std::vector<FormValue> short_values = {FormValue::from_string("x")};
    check(!array.append(short_values).has_value(), "wrong arity is rejected");
    array.remove(0);
    check(array.array_issue() == ArrayIssue::TooFew, "removing below min is reported, not blocked");
}

void test_dirty_and_reset() {
    FieldArray array(items_schema());
    const std::vector<std::vector<FormValue>> seed = {row_values("A", "1"), row_values("B", "2")};
    check(array.reset_to(seed) && array.size() == 2 && !array.dirty(), "reset(values) is pristine");
    const RowKey first = array.key_at(0);
    array.set_value(0, "qty", FormValue::from_string("5"));
    check(array.dirty(), "an edited cell makes the array dirty");
    array.reset();
    check(!array.dirty() && array.row(0)->field("qty")->value.text == "1" &&
              array.key_at(0) != first,
          "reset() restores values under fresh keys");
    array.append(row_values("C", "3"));
    check(array.dirty(), "a new row is dirty");
    array.remove(2);
    check(!array.dirty(), "removing it again restores the baseline");
    array.swap(0, 1);
    check(array.dirty(), "reordering is dirty");
    check(array.reset_to(seed) && array.key_at(0) != first, "reset(values) assigns fresh keys");
    const std::vector<std::vector<FormValue>> bad = {row_values("A", "1"),
                                                     {FormValue::from_string("lonely")}};
    check(!array.reset_to(bad) && array.size() == 2, "a bad reset leaves the rows untouched");
    std::vector<std::vector<FormValue>> too_many(4, row_values("A", "1"));
    check(!array.reset_to(too_many), "reset beyond max_rows is rejected");
}

void test_update_and_replace() {
    FieldArray array(items_schema());
    const std::vector<std::vector<FormValue>> seed = {row_values("A", "1"), row_values("B", "2")};
    check(array.reset_to(seed), "seeded");
    const RowKey first = array.key_at(0);
    check(array.update(0, row_values("Z", "9")) && array.key_at(0) == first &&
              array.row(0)->field("qty")->value.text == "9" && array.dirty(),
          "update() writes the row in place");
    check(!array.update(2, row_values("Z", "9")) &&
              !array.update(0, std::vector<FormValue>{FormValue::from_string("lonely")}),
          "update() refuses a bad index or arity");

    const std::vector<std::vector<FormValue>> other = {row_values("C", "3")};
    check(array.replace(other) && array.size() == 1 && array.key_at(0) != first && array.dirty(),
          "replace() makes new rows and leaves the array dirty");
    array.reset();
    check(array.size() == 2 && !array.dirty() && array.row(1)->field("qty")->value.text == "2",
          "reset() returns to the baseline replace() kept");
    std::vector<std::vector<FormValue>> too_many(4, row_values("A", "1"));
    check(!array.replace(too_many) && array.size() == 2, "replace() beyond max_rows is rejected");
}

} // namespace

int main() {
    test_update_and_replace();
    test_keys_survive_reordering();
    test_validation_and_bounds();
    test_dirty_and_reset();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "forms_field_array: ok\n";
    return 0;
}
