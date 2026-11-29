// SPDX-License-Identifier: MIT
//
// ICU MessageFormat subset (docs/design/message-format.md; issues #195, #1046): parsing errors,
// arguments, plural/ordinal/select, offsets, apostrophes, per-language CLDR categories, and the
// catalog/service wiring. Deterministic: explicit patterns and arguments, no ICU data, no locale.

#include "appfw_i18n_test_support.hpp"
#include "tessera/appfw/message_format.hpp"
#include "tessera/appfw/plural_rules.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace i18n_test {
namespace {

using tessera::appfw::MessageArgument;
using tessera::appfw::MessageErrorCode;
using tessera::appfw::ParsedMessage;
using tessera::appfw::plural_category;
using tessera::appfw::PluralCategory;

std::string render(std::string_view pattern, std::string_view locale,
                   std::vector<MessageArgument> arguments = {}) {
    auto parsed = ParsedMessage::parse(pattern);
    if (!parsed) {
        return "<parse error: " +
               std::string(tessera::appfw::message_error_name(parsed.error().code)) + ">";
    }
    auto text = parsed->format(locale, arguments);
    if (!text) {
        return "<format error: " +
               std::string(tessera::appfw::message_error_name(text.error().code)) + ">";
    }
    return *text;
}

MessageErrorCode parse_error(std::string_view pattern) {
    auto parsed = ParsedMessage::parse(pattern);
    return parsed ? MessageErrorCode::TooLarge : parsed.error().code;
}

constexpr std::string_view kOrders =
    "{count, plural, =0 {No orders} one {# order} other {# orders}}";

void arguments_and_literals() {
    expect(render("Orders", "en") == "Orders", "a literal pattern is returned as written");
    expect(ParsedMessage::parse("Orders")->is_literal(), "a plain pattern is literal");
    expect(!ParsedMessage::parse("Hi {name}")->is_literal(), "an argument pattern is not literal");
    expect(render("Hello, {name}!", "en", {{"name", std::string_view("Ada")}}) == "Hello, Ada!",
           "a string argument is substituted");
    expect(render("{n} of {total}", "en", {{"n", std::int64_t{3}}, {"total", std::int64_t{10}}}) ==
               "3 of 10",
           "integer arguments print as digits");
    expect(render("{ x }", "en", {{"x", 2.5}}) == "2.5",
           "a double prints shortest and spaced names work");
    expect(render("{n, number}", "de", {{"n", 4.0}}) == "4", "number is locale independent");
    expect(render("{a}{b}", "en", {{"a", std::int64_t{1}}, {"b", std::string_view("x")}}) == "1x",
           "adjacent arguments");
}

void plural_forms() {
    const auto count = [](std::int64_t n, std::string_view locale = "en") {
        return render(kOrders, locale, {{"count", n}});
    };
    expect(count(0) == "No orders", "=0 beats the category keyword");
    expect(count(1) == "1 order", "one");
    expect(count(2) == "2 orders", "other");
    expect(render(kOrders, "en", {{"count", 1.5}}) == "1.5 orders", "a fraction is other in en");
    expect(count(0, "ja") == "No orders", "exact match is language independent");

    // Exact wins even when written after the category.
    expect(render("{n, plural, one {a} =1 {b} other {c}}", "en", {{"n", std::int64_t{1}}}) == "b",
           "an exact branch wins regardless of order");

    // offset: the keyword uses n - offset, =N uses n, # prints n - offset.
    const std::string_view guests = "{n, plural, offset:1 =0 {nobody} =1 {just you} one {you and # "
                                    "other} other {you and # others}}";
    expect(render(guests, "en", {{"n", std::int64_t{0}}}) == "nobody", "offset: exact 0");
    expect(render(guests, "en", {{"n", std::int64_t{1}}}) == "just you", "offset: exact 1");
    expect(render(guests, "en", {{"n", std::int64_t{2}}}) == "you and 1 other", "offset: one");
    expect(render(guests, "en", {{"n", std::int64_t{5}}}) == "you and 4 others", "offset: other");

    // A category with no branch falls back to other; no crash.
    expect(render("{n, plural, other {x#}}", "ru", {{"n", std::int64_t{2}}}) == "x2",
           "a missing category falls back to other");
    expect(render("{n, plural, one {1} few {few} many {many} other {o}}", "ru",
                  {{"n", std::int64_t{22}}}) == "few",
           "ru few");
    expect(render("{n, plural, one {1} few {few} many {many} other {o}}", "ru",
                  {{"n", std::int64_t{25}}}) == "many",
           "ru many");
    expect(render("{n, plural, one {1} few {few} many {many} other {o}}", "ru",
                  {{"n", std::int64_t{21}}}) == "1",
           "ru one");
    expect(render("{n, plural, other {x}}", "en", {{"n", -1.0}}) == "x", "negative numbers work");
    expect(render("{n, plural, one {a} few {b} other {c}}", "pl", {{"n", std::int64_t{3}}}) == "b",
           "few under pl");
    expect(render("{n, plural, one {a} few {b} other {c}}", "en", {{"n", std::int64_t{3}}}) == "c",
           "the same count is other under en");
    expect(render("{n, plural, zero {z} other {o}}", "ar", {{"n", std::int64_t{0}}}) == "z",
           "zero category under ar");
}

void ordinals_and_select() {
    const std::string_view place = "{n, selectordinal, one {#st} two {#nd} few {#rd} other {#th}}";
    const auto at = [&](std::int64_t n) { return render(place, "en", {{"n", n}}); };
    expect(at(1) == "1st" && at(2) == "2nd" && at(3) == "3rd" && at(4) == "4th", "en ordinals");
    expect(at(11) == "11th" && at(12) == "12th" && at(13) == "13th", "teens are th");
    expect(at(21) == "21st" && at(102) == "102nd", "21st and 102nd");
    expect(render(place, "de", {{"n", std::int64_t{1}}}) == "1th", "no ordinal rule: other");

    const std::string_view gender = "{g, select, female {She} male {He} other {They}} left";
    expect(render(gender, "en", {{"g", std::string_view("female")}}) == "She left", "select hit");
    expect(render(gender, "en", {{"g", std::string_view("zzz")}}) == "They left", "select other");

    // Nesting: a # inside a select inside a plural still means the plural's number.
    const std::string_view nested =
        "{n, plural, one {{g, select, male {He has # item} other {# item}}} other {# items}}";
    expect(render(nested, "en", {{"n", std::int64_t{1}}, {"g", std::string_view("male")}}) ==
               "He has 1 item",
           "nested select inside plural");
    expect(render("{a, select, x {{b, plural, one {1 b} other {# bs}}} other {-}}", "en",
                  {{"a", std::string_view("x")}, {"b", std::int64_t{3}}}) == "3 bs",
           "nested plural inside select");
}

void apostrophes_and_hash() {
    expect(render("It''s", "en") == "It's", "'' is one apostrophe");
    expect(render("don't", "en") == "don't", "a lone apostrophe is literal");
    expect(render("'{'literal'}'", "en") == "{literal}", "quoted braces are literal");
    expect(render("'{name}'", "en", {{"name", std::string_view("x")}}) == "{name}",
           "a quoted argument is text");
    expect(render("# and {n}", "en", {{"n", std::int64_t{1}}}) == "# and 1",
           "# outside a plural is literal");
    expect(render("{n, plural, other {'#' is #}}", "en", {{"n", std::int64_t{3}}}) == "# is 3",
           "a quoted # in a plural is literal");
    expect(render("{n, plural, other {{g, select, other {# for {g}}}}}", "en",
                  {{"n", std::int64_t{7}}, {"g", std::string_view("us")}}) == "7 for us",
           "pound through a nested select");
}

void parse_errors() {
    expect(parse_error("{name") == MessageErrorCode::UnbalancedBrace, "unterminated argument");
    expect(parse_error("a } b") == MessageErrorCode::UnbalancedBrace, "stray close brace");
    expect(parse_error("{}") == MessageErrorCode::ExpectedArgumentName, "empty argument");
    expect(parse_error("{n, duration}") == MessageErrorCode::UnknownArgumentType,
           "an unsupported argument type is rejected");
    expect(parse_error("{n, number, bogus}") == MessageErrorCode::UnknownArgumentType,
           "unknown number styles are rejected, not ignored");
    expect(parse_error("{n, plural, one {a}}") == MessageErrorCode::MissingOtherBranch,
           "plural needs other");
    expect(parse_error("{g, select, a {x}}") == MessageErrorCode::MissingOtherBranch,
           "select needs other");
    expect(parse_error("{n, plural, one {a} one {b} other {c}}") ==
               MessageErrorCode::DuplicateSelector,
           "duplicate selector");
    expect(parse_error("{n, plural, lots {a} other {c}}") == MessageErrorCode::InvalidSelector,
           "unknown plural keyword");
    expect(parse_error("{n, plural, =x {a} other {c}}") == MessageErrorCode::InvalidSelector,
           "bad exact selector");
    expect(parse_error("{n, plural, offset:-1 other {c}}") == MessageErrorCode::InvalidOffset,
           "negative offset");
    expect(parse_error("{n, plural, other x}") == MessageErrorCode::ExpectedBranch,
           "branch needs a body");
    expect(parse_error("{n, plural, other {a}") == MessageErrorCode::UnbalancedBrace,
           "unterminated plural");

    std::string deep;
    for (int i = 0; i < 20; ++i) {
        deep += "{a, select, x {";
    }
    deep += "z";
    for (int i = 0; i < 20; ++i) {
        deep += "} other {}}";
    }
    expect(parse_error(deep) == MessageErrorCode::TooDeep, "nesting is bounded");
    expect(parse_error(std::string(ParsedMessage::kMaxPatternBytes + 1, 'a')) ==
               MessageErrorCode::TooLarge,
           "pattern size is bounded");
}

void format_errors() {
    expect(render("{name}", "en") == "<format error: missing argument>", "missing argument");
    expect(render("{n, plural, other {x}}", "en", {{"n", std::string_view("1")}}) ==
               "<format error: argument type mismatch>",
           "plural over a string");
    expect(render("{g, select, other {x}}", "en", {{"g", std::int64_t{1}}}) ==
               "<format error: argument type mismatch>",
           "select over a number");
    expect(render("{n, number}", "en", {{"n", std::string_view("1")}}) ==
               "<format error: argument type mismatch>",
           "number over a string");
}

void cldr_categories() {
    const auto is = [](std::string_view locale, double n, PluralCategory expected,
                       bool ordinal = false) {
        return plural_category(locale, n, ordinal) == expected;
    };
    expect(is("en_US", 1, PluralCategory::One) && is("en-GB", 1, PluralCategory::One),
           "region and dash tags use the language");
    expect(is("en", 0, PluralCategory::Other) && is("en", 1.0, PluralCategory::One), "en");
    expect(is("fr", 0, PluralCategory::One) && is("fr", 1.5, PluralCategory::One) &&
               is("fr", 2, PluralCategory::Other),
           "fr counts 0 and 1 as one");
    expect(is("ja", 1, PluralCategory::Other), "ja has only other");
    expect(is("xx", 1, PluralCategory::Other), "an unknown language has only other");
    expect(is("pl", 1, PluralCategory::One) && is("pl", 3, PluralCategory::Few) &&
               is("pl", 12, PluralCategory::Many) && is("pl", 1.5, PluralCategory::Other),
           "pl");
    expect(is("ar", 0, PluralCategory::Zero) && is("ar", 2, PluralCategory::Two) &&
               is("ar", 7, PluralCategory::Few) && is("ar", 25, PluralCategory::Many) &&
               is("ar", 100, PluralCategory::Other),
           "ar");
    expect(is("cs", 3, PluralCategory::Few) && is("cs", 1.5, PluralCategory::Many), "cs");
    expect(is("en", 2, PluralCategory::Two, true) && is("en", 3, PluralCategory::Few, true),
           "en ordinal");
}

// #1107: the wider CLDR cardinal/ordinal table.
void cldr_wider_table() {
    const auto is = [](std::string_view locale, double n, PluralCategory expected,
                       bool ordinal = false) {
        return plural_category(locale, n, ordinal) == expected;
    };
    expect(is("he", 1, PluralCategory::One) && is("he", 2, PluralCategory::Two) &&
               is("he", 5, PluralCategory::Other),
           "he");
    expect(is("lt", 1, PluralCategory::One) && is("lt", 3, PluralCategory::Few) &&
               is("lt", 11, PluralCategory::Other) && is("lt", 21, PluralCategory::One) &&
               is("lt", 1.5, PluralCategory::Many),
           "lt");
    expect(is("lv", 0, PluralCategory::Zero) && is("lv", 21, PluralCategory::One) &&
               is("lv", 11, PluralCategory::Zero) && is("lv", 2, PluralCategory::Other),
           "lv");
    expect(is("ro", 1, PluralCategory::One) && is("ro", 0, PluralCategory::Few) &&
               is("ro", 19, PluralCategory::Few) && is("ro", 20, PluralCategory::Other),
           "ro");
    expect(is("sl", 101, PluralCategory::One) && is("sl", 2, PluralCategory::Two) &&
               is("sl", 4, PluralCategory::Few) && is("sl", 5, PluralCategory::Other),
           "sl");
    expect(is("hr", 21, PluralCategory::One) && is("sr", 3, PluralCategory::Few) &&
               is("bs", 12, PluralCategory::Other),
           "hr, sr and bs");
    expect(is("ga", 2, PluralCategory::Two) && is("ga", 5, PluralCategory::Few) &&
               is("ga", 8, PluralCategory::Many) && is("ga", 11, PluralCategory::Other),
           "ga");
    expect(is("cy", 0, PluralCategory::Zero) && is("cy", 6, PluralCategory::Many) &&
               is("cy", 4, PluralCategory::Other),
           "cy");
    expect(is("mt", 0, PluralCategory::Few) && is("mt", 15, PluralCategory::Many) &&
               is("mt", 20, PluralCategory::Other),
           "mt");
    expect(is("be", 2, PluralCategory::Few) && is("be", 5, PluralCategory::Many), "be");
    expect(is("hi", 0, PluralCategory::One) && is("hi", 1, PluralCategory::One) &&
               is("hi", 2, PluralCategory::Other),
           "hi counts 0 and 1 as one");
    expect(is("da", 1, PluralCategory::One) && is("da", 0.5, PluralCategory::One) &&
               is("da", 2, PluralCategory::Other),
           "da");
    expect(is("is", 21, PluralCategory::One) && is("is", 11, PluralCategory::Other), "is");
    expect(is("es", 1000000, PluralCategory::Many) && is("fr", 2000000, PluralCategory::Many) &&
               is("it", 1000000, PluralCategory::Many) && is("pt", 1000000, PluralCategory::Many) &&
               is("es", 1000, PluralCategory::Other),
           "the Romance many of whole millions");
    expect(is("fr", 1, PluralCategory::One, true) && is("fr", 2, PluralCategory::Other, true) &&
               is("sv", 22, PluralCategory::One, true) &&
               is("sv", 12, PluralCategory::Other, true) &&
               is("it", 11, PluralCategory::Many, true) && is("hu", 5, PluralCategory::One, true),
           "ordinals of fr, sv, it and hu");
    // The wired path: a formatted plural of a language the old table lacked.
    expect(render("{n, plural, one {# dan} few {# dana} other {# dana2}}", "hr",
                  {{"n", std::int64_t{3}}}) == "3 dana",
           "a plural formats through the extended table");
    expect(render("{n, plural, one {# fichier} many {# de fichiers} other {# fichiers}}", "fr",
                  {{"n", std::int64_t{1000000}}}) == "1000000 de fichiers",
           "fr many selects its branch");
}

MessageEntry entry(std::string_view id, std::string_view locale, std::string_view text) {
    return MessageEntry{id, locale, {text}};
}

void catalog_and_service() {
    const std::vector<MessageEntry> messages = {
        entry("orders.count", "en", kOrders),
        entry("orders.count", "de", "{count, plural, one {# Bestellung} other {# Bestellungen}}"),
        entry("greet", "en", "Hello, {name}!"),
    };
    MessageCatalogConfig config;
    config.messages = messages;
    config.default_locale = "en";
    const LocaleTable table = make_table();
    auto catalog = MessageCatalog::create(config, table);
    if (!expect(catalog.has_value(), "a valid ICU catalog builds")) {
        return;
    }
    const std::vector<MessageArgument> two = {{"count", std::int64_t{2}}};
    expect(catalog->format("orders.count", "en", two) == "2 orders", "catalog formats en");
    expect(catalog->format("orders.count", "de", two) == "2 Bestellungen", "catalog formats de");
    expect(catalog->format("orders.count", "ar", two) == "2 orders",
           "a locale without a bundle falls back to the default pattern");
    expect(catalog->format("nope", "en", two) == "nope", "a missing id is the visible key");
    expect(catalog->format("greet", "en", two) == "greet", "a format error shows the visible id");
    expect(catalog->format("orders.count", "de_AT", two) == "2 Bestellungen",
           "the language step of the chain feeds the formatter");
    expect(catalog->diagnostics().format_errors == 1, "the format error is counted");
    expect(catalog->text("orders.count", "en") == kOrders, "text() still returns the raw pattern");

    const std::vector<MessageEntry> bad = {entry("x", "en", "{n, plural, one {a}}")};
    MessageCatalogConfig bad_config;
    bad_config.messages = bad;
    bad_config.default_locale = "en";
    auto rejected = MessageCatalog::create(bad_config, table);
    expect(!rejected.has_value() &&
               rejected.error().code == tessera::appfw::I18nErrorCode::MalformedMessage &&
               rejected.error().subject == "x",
           "a malformed pattern is a build-time error naming the id");

    // The service formats in the current locale; a change re-renders, no relayout bug.
    Harness harness;
    expect(harness.service.format("orders.title", {}) == "Orders", "service literal in en");
    harness.service.set_requests({"de"});
    expect(harness.service.format("orders.title", {}) == "Bestellungen",
           "service follows the epoch");
}

} // namespace

int run_format_tests() {
    arguments_and_literals();
    plural_forms();
    ordinals_and_select();
    apostrophes_and_hash();
    parse_errors();
    format_errors();
    cldr_categories();
    cldr_wider_table();
    catalog_and_service();
    return g_failures;
}

} // namespace i18n_test
