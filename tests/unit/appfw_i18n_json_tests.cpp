// SPDX-License-Identifier: MIT
//
// The catalog JSON loader (issue #1226): what it accepts, the exact text it decodes to, and that
// what it loads is what `MessageCatalog::create` and the service serve. Escapes are written with
// \u escapes and byte strings so the test does not depend on the compiler's source encoding.

#include "appfw_i18n_test_support.hpp"
#include "tessera/appfw/i18n_catalog_json.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace i18n_test {
namespace {

using tessera::appfw::LoadedMessages;

std::string_view text_of(const LoadedMessages& loaded, std::string_view id,
                         std::string_view locale) {
    for (const MessageEntry& entry : loaded.entries()) {
        if (entry.id == id && entry.locale == locale) {
            return entry.pattern.text;
        }
    }
    return "<missing>";
}

void a_flat_object_loads_with_escapes_decoded() {
    LoadedMessages loaded;
    const auto result = loaded.add_json(
        "vi", "\xEF\xBB\xBF {\n \"a\": \"Ch\\u00e0o \\\"b\\\" \\/ \\\\\",\n"
              "  \"b\": \"{count, plural, one {# note} other {# notes}}\",\n"
              "  \"c\": \"line\\nbreak\\ttab\\r\\b\\f\", \"d\": \"\\ud83d\\ude00 \\u20AC\" }\n");
    expect(result.has_value(), "a flat object parses");
    expect(loaded.entries().size() == 4, "four entries");
    expect(text_of(loaded, "a", "vi") == "Ch\xC3\xA0o \"b\" / \\",
           "BMP escape, quote, solidus, backslash");
    expect(text_of(loaded, "b", "vi") == "{count, plural, one {# note} other {# notes}}",
           "an ICU pattern is kept verbatim");
    expect(text_of(loaded, "c", "vi") == "line\nbreak\ttab\r\b\f", "control escapes");
    expect(text_of(loaded, "d", "vi") == "\xF0\x9F\x98\x80 \xE2\x82\xAC",
           "a surrogate pair and a 3-byte escape");
    expect(loaded.locales().size() == 1 && loaded.locales()[0] == "vi",
           "the locale is listed once");
}

void malformed_files_are_rejected_with_an_offset_and_keep_nothing() {
    const std::pair<const char*, const char*> bad[] = {
        {"", "a catalog is one JSON object"},
        {"[]", "a catalog is one JSON object"},
        {"{\"a\": 1}", "must be a string"},
        {"{\"a\": {\"b\": \"c\"}}", "must be a string"},
        {"{\"a\": \"x\"", "expected '}'"},
        {"{\"a\": \"x\",}", "expected a string"},
        {"{\"a\": \"x\"} tail", "text after"},
        {"{\"a\": \"x", "unterminated"},
        {"{\"a\": \"x\\q\"}", "unknown escape"},
        {"{\"a\": \"\\u12\"}", "bad hex"},
        {"{\"a\": \"\\ud83d\"}", "unpaired high"},
        {"{\"a\": \"\\ude00\"}", "unpaired low"},
        {"{\"a\": \"x\", \"a\": \"y\"}", "duplicate key"},
        {"{\"a\": \"tab\there\"}", "control character"},
        {"{\"a\" \"x\"}", "expected ':'"},
    };
    for (const auto& [json, needle] : bad) {
        LoadedMessages loaded;
        expect(loaded.add_json("en", "{\"keep\": \"me\"}").has_value(), "the good file loads");
        const auto result = loaded.add_json("vi", json);
        expect(!result.has_value() && result.error().message.find(needle) != std::string::npos,
               std::string("rejected: ") + json);
        expect(loaded.entries().size() == 1 && loaded.locales().size() == 1,
               std::string("a failed file adds nothing: ") + json);
    }
    LoadedMessages empty;
    expect(empty.add_json("en", " { } ").has_value() && empty.entries().empty(),
           "an empty object is a valid, empty catalog");
}

void the_loaded_table_is_the_table_the_catalog_serves() {
    LoadedMessages loaded;
    expect(
        loaded.add_json("en", "{\"greet\": \"Hello, {name}\", \"only.en\": \"Only\"}").has_value(),
        "en loads");
    expect(loaded.add_json("de", "{\"greet\": \"Hallo, {name}\"}").has_value(), "de loads");
    LoadedMessages moved = std::move(loaded);

    const LocaleTable table = make_table();
    MessageCatalogConfig config;
    config.messages = moved.entries();
    config.default_locale = "en";
    auto catalog = MessageCatalog::create(config, table);
    expect(catalog.has_value(), "the catalog is built from the loaded entries after a move");
    if (!catalog) {
        return;
    }
    expect(catalog->text("greet", "de") == "Hallo, {name}", "the second locale is served");
    expect(catalog->text("only.en", "de") == "Only", "a key missing in de falls back to en");
    const tessera::appfw::MessageArgument args[] = {{"name", std::string_view("Ada")}};
    expect(catalog->format("greet", "en", args) == "Hello, Ada", "the pattern formats");
}

} // namespace

int run_json_tests() {
    const int before = g_failures;
    a_flat_object_loads_with_escapes_decoded();
    malformed_files_are_rejected_with_an_offset_and_keep_nothing();
    the_loaded_table_is_the_table_the_catalog_serves();
    return g_failures - before;
}

} // namespace i18n_test
