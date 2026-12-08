// SPDX-License-Identifier: MIT
//
// The i18next catalog import (docs/specs/store-i18n-shims-v1.md section 4.4, ADR-106, issue #1530):
// nested keys flatten, `{{name}}` becomes ICU, plural suffix keys fuse into a plural message.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/jsx/i18next_import.hpp"
#include "tessera/compiler/jsx/json.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lowering_module_test;

std::string convert(std::string_view json, std::string_view ns,
                    std::vector<std::string>* notes = nullptr) {
    std::string error;
    const auto result = jsx::import_i18next(json, ns, error);
    check(result.has_value(), "imports: " + error);
    if (!result) {
        return {};
    }
    if (notes != nullptr) {
        *notes = result->notes;
    }
    return result->catalog_json;
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_nested_keys_flatten_with_the_namespace() {
    const std::string out =
        convert(R"({"menu":{"file":{"open":"Open"}},"title":"Hi {{name}}"})", "common");
    check(contains(out, "\"common.menu.file.open\": \"Open\""),
          "nested key flattens under ns: " + out);
    check(contains(out, "\"common.title\": \"Hi {name}\""), "interpolation becomes ICU: " + out);
    const std::string bare = convert(R"({"a":{"b":"x"}})", "");
    check(contains(bare, "\"a.b\": \"x\"") && !contains(bare, "common"), "no ns, no prefix");
    check(jsx::json::parse(out).has_value(), "the output is valid JSON");
}

void test_plural_suffix_keys_fuse() {
    const std::string out =
        convert(R"({"item_one":"{{count}} item","item_other":"{{count}} items","other":"x"})", "");
    check(contains(out, "\"item\": \"{count, plural, one {# item} other {# items}}\""),
          "plural forms fuse with # for count: " + out);
    check(contains(out, "\"other\": \"x\""), "a plain key stays");
    std::vector<std::string> notes;
    const std::string lone = convert(R"({"k_one":"a"})", "", &notes);
    check(!contains(lone, "\"k\"") && notes.size() == 1,
          "forms without _other are skipped with a note");
}

void test_icu_quoting_and_notes() {
    std::vector<std::string> notes;
    const std::string out = convert(
        R"({"a":"It's {braces}","b":"{{- raw}}","c":"{{n, number}}","d":["x"],"e":3})", "", &notes);
    check(contains(out, "\"a\": \"It''s '{'braces'}'\""),
          "apostrophes and braces are quoted: " + out);
    check(contains(out, "\"b\": \"{raw}\""), "the unescape marker is dropped: " + out);
    check(contains(out, "\"c\": \"{n}\""), "a format spec keeps the name: " + out);
    check(notes.size() == 3, "format, array and number are noted: " + std::to_string(notes.size()));
}

void test_a_non_object_is_an_error() {
    std::string error;
    check(!jsx::import_i18next("[1]", "", error).has_value() && !error.empty(),
          "an array is rejected");
    error.clear();
    check(!jsx::import_i18next("{", "", error).has_value() && !error.empty(),
          "bad JSON is rejected");
    check(convert("{}", "") == "{}\n", "an empty file is an empty catalog");
}

} // namespace

int main() {
    test_nested_keys_flatten_with_the_namespace();
    test_plural_suffix_keys_fuse();
    test_icu_quoting_and_notes();
    test_a_non_object_is_an_error();
    return finish("i18next_import");
}
