// SPDX-License-Identifier: MIT
//
// ICU MessageFormat subset (docs/specs/i18n-v1.md sections 2 and 8.1): substitution, plural with
// offset and exact matches, selectordinal, select, nesting, quoting, rejected forms, and the
// catalog hookup. Plural rules are a fake, so no CLDR data and no ICU pack is involved.

#include "appfw_i18n_test_support.hpp"
#include "tessera/appfw/i18n_message_format.hpp"

#include <array>
#include <string>
#include <string_view>

namespace i18n_test {
namespace {

using tessera::appfw::CompiledMessage;
using tessera::appfw::MessageArg;
using tessera::appfw::MessageFormatErrorCode;
using tessera::appfw::PluralCategory;
using tessera::appfw::PluralRules;

// English-like cardinals (1 -> one) plus a Slavic-ish "few" for 2..4 under locale "pl", and the
// English ordinals (1st/2nd/3rd) for selectordinal.
class FakeRules final : public PluralRules {
public:
    PluralCategory select(std::string_view locale, double value, bool ordinal) const override {
        const auto whole = static_cast<long long>(value);
        if (ordinal) {
            if (whole % 10 == 1 && whole % 100 != 11) {
                return PluralCategory::One;
            }
            if (whole % 10 == 2 && whole % 100 != 12) {
                return PluralCategory::Two;
            }
            if (whole % 10 == 3 && whole % 100 != 13) {
                return PluralCategory::Few;
            }
            return PluralCategory::Other;
        }
        if (value == 0.0 && locale == "ar") {
            return PluralCategory::Zero;
        }
        if (locale == "pl" && whole >= 2 && whole <= 4) {
            return PluralCategory::Few;
        }
        return value == 1.0 ? PluralCategory::One : PluralCategory::Other;
    }
};

std::string run(std::string_view pattern, std::string_view locale,
                std::initializer_list<MessageArg> args, const PluralRules* rules) {
    auto compiled = CompiledMessage::compile(pattern);
    if (!compiled.has_value()) {
        return "<compile error>";
    }
    const std::vector<MessageArg> list(args);
    auto out = compiled->format(locale, list, rules);
    return out.has_value() ? *out : "<format error>";
}

MessageFormatErrorCode compile_error(std::string_view pattern) {
    auto compiled = CompiledMessage::compile(pattern);
    return compiled.has_value() ? MessageFormatErrorCode::MissingArgument : compiled.error().code;
}

constexpr std::string_view kOrders =
    "{count, plural, =0 {No orders} one {# order} other {# orders}}";

void substitution_and_quoting() {
    const FakeRules rules;
    expect(run("Hello {name}!", "en", {{"name", std::string_view("Ada")}}, &rules) == "Hello Ada!",
           "string substitution");
    expect(run("{n} items", "en", {{"n", std::int64_t{42}}}, nullptr) == "42 items",
           "integer substitution");
    expect(run("{x}", "en", {{"x", 1.5}}, nullptr) == "1.5", "real substitution");
    expect(run("It''s '{literal}'", "en", {}, nullptr) == "It's {literal}", "apostrophe quoting");
    expect(run("don't", "en", {}, nullptr) == "don't", "a lone apostrophe is literal");
    expect(CompiledMessage::compile("plain text")->is_literal(), "no arguments is literal");
    expect(!CompiledMessage::compile("a {b}")->is_literal(), "an argument is not literal");
}

void plural_forms() {
    const FakeRules rules;
    const auto count = [&](std::int64_t n, std::string_view locale = "en") {
        return run(kOrders, locale, {{"count", n}}, &rules);
    };
    expect(count(0) == "No orders", "exact =0 beats the category");
    expect(count(1) == "1 order", "one");
    expect(count(5) == "5 orders", "other");
    expect(run("{n, plural, one {a} few {b} other {c}}", "pl", {{"n", std::int64_t{3}}}, &rules) ==
               "b",
           "few under pl");
    expect(run("{n, plural, one {a} few {b} other {c}}", "en", {{"n", std::int64_t{3}}}, &rules) ==
               "c",
           "the same count is other under en");
    expect(run("{n, plural, zero {z} other {o}}", "ar", {{"n", std::int64_t{0}}}, &rules) == "z",
           "zero category");
    // A category the pattern lacks falls to other; null rules mean other as well.
    expect(run("{n, plural, few {b} other {c}}", "pl", {{"n", std::int64_t{2}}}, &rules) == "b",
           "present category");
    expect(run("{n, plural, one {a} other {c}}", "pl", {{"n", std::int64_t{3}}}, &rules) == "c",
           "missing category falls back to other");
    expect(run("{n, plural, one {a} other {c}}", "en", {{"n", std::int64_t{1}}}, nullptr) == "c",
           "no rules: other");
    expect(run("{n, plural, =1 {exact} other {c}}", "en", {{"n", std::int64_t{1}}}, nullptr) ==
               "exact",
           "no rules: exact still matches");
    // offset: the category and # use value - offset; exact matches use the raw value.
    constexpr std::string_view kOffset =
        "{n, plural, offset:1 =0 {nobody} =1 {just you} one {you and # other} other {you and # "
        "others}}";
    expect(run(kOffset, "en", {{"n", std::int64_t{0}}}, &rules) == "nobody", "offset exact 0");
    expect(run(kOffset, "en", {{"n", std::int64_t{1}}}, &rules) == "just you", "offset exact 1");
    expect(run(kOffset, "en", {{"n", std::int64_t{2}}}, &rules) == "you and 1 other", "offset one");
    expect(run(kOffset, "en", {{"n", std::int64_t{5}}}, &rules) == "you and 4 others",
           "offset other");
    expect(run("{n, plural, other {#}}", "en", {{"n", 2.5}}, nullptr) == "2.5",
           "a fractional # is shortest round trip");
}

void ordinal_select_and_nesting() {
    const FakeRules rules;
    constexpr std::string_view kOrd =
        "{n, selectordinal, one {#st} two {#nd} few {#rd} other {#th}}";
    for (const auto& [n, expected] : std::array<std::pair<std::int64_t, std::string_view>, 5>{
             {{1, "1st"}, {2, "2nd"}, {3, "3rd"}, {11, "11th"}, {22, "22nd"}}}) {
        expect(run(kOrd, "en", {{"n", n}}, &rules) == expected, "selectordinal");
    }
    constexpr std::string_view kSelect = "{g, select, female {her} male {his} other {their}}";
    expect(run(kSelect, "en", {{"g", std::string_view("female")}}, nullptr) == "her", "select hit");
    expect(run(kSelect, "en", {{"g", std::string_view("x")}}, nullptr) == "their",
           "select miss -> other");
    // select wrapping plural, # still refers to the plural, quoted # stays literal.
    constexpr std::string_view kNested =
        "{g, select, female {{n, plural, one {She has # cat} other {She has # cats}}} other "
        "{{n, plural, one {They have '#' cat: #} other {They have # cats}}}}";
    expect(run(kNested, "en", {{"g", std::string_view("female")}, {"n", std::int64_t{1}}},
               &rules) == "She has 1 cat",
           "nested plural in select");
    expect(run(kNested, "en", {{"g", std::string_view("zz")}, {"n", std::int64_t{1}}}, &rules) ==
               "They have # cat: 1",
           "quoted pound is literal");
    // # inside a select nested in a plural still means the plural's number.
    expect(run("{n, plural, other {{g, select, other {# for {g}}}}}", "en",
               {{"n", std::int64_t{7}}, {"g", std::string_view("us")}}, nullptr) == "7 for us",
           "pound through a nested select");
}

void rejected_forms_and_format_errors() {
    using Code = MessageFormatErrorCode;
    expect(compile_error("{a") == Code::UnbalancedBrace, "unterminated argument");
    expect(compile_error("a }") == Code::UnbalancedBrace, "stray close brace");
    expect(compile_error("{}") == Code::EmptyArgumentName, "empty name");
    expect(compile_error("{n, number}") == Code::UnsupportedArgumentType,
           "number is not supported");
    expect(compile_error("{n, date, short}") == Code::UnsupportedArgumentType, "date neither");
    expect(compile_error("{n, plural, one {a}}") == Code::MissingOtherCase, "plural needs other");
    expect(compile_error("{n, select, a {x}}") == Code::MissingOtherCase, "select needs other");
    expect(compile_error("{n, plural, many2 {a} other {b}}") == Code::MalformedCase,
           "unknown category");
    expect(compile_error("{n, plural, =x {a} other {b}}") == Code::MalformedCase, "bad exact");
    expect(compile_error("{n, plural, one {a} one {b} other {c}}") == Code::DuplicateCase,
           "duplicate case");
    expect(compile_error("{n, plural, offset:x one {a} other {b}}") == Code::MalformedOffset,
           "bad offset");
    expect(compile_error("{n, plural, one a other {b}}") == Code::MalformedCase,
           "case without body");
    std::string deep = "x";
    for (int level = 0; level < 12; ++level) {
        deep = "{a, select, other {" + deep + "}}";
    }
    expect(compile_error(deep) == Code::NestingTooDeep, "nesting is bounded");

    auto compiled = CompiledMessage::compile("{a} {n, plural, other {x}} {s, select, other {y}}");
    expect(compiled.has_value(), "fixture compiles");
    const std::vector<MessageArg> none;
    auto missing = compiled->format("en", none, nullptr);
    expect(!missing.has_value() && missing.error().code == Code::MissingArgument &&
               missing.error().subject == "a",
           "a missing argument is an error value naming it");
    const std::vector<MessageArg> wrong{{"a", std::int64_t{1}}, {"n", std::string_view("x")}};
    auto mismatch = compiled->format("en", wrong, nullptr);
    expect(!mismatch.has_value() && mismatch.error().code == Code::ArgumentTypeMismatch,
           "plural over a string is a type mismatch");
    const std::vector<MessageArg> wrong_select{
        {"a", std::int64_t{1}}, {"n", std::int64_t{1}}, {"s", std::int64_t{1}}};
    expect(compiled->format("en", wrong_select, nullptr).error().code == Code::ArgumentTypeMismatch,
           "select over a number is a type mismatch");
}

void catalog_hookup() {
    static constexpr MessageEntry kEntries[] = {
        {"orders.count", "en", {kOrders}},
        {"orders.count", "de", {"{count, plural, one {# Bestellung} other {# Bestellungen}}"}},
        {"orders.bad", "en", {"{count, number}"}},
        {"orders.plain", "en", {"Plain"}},
    };
    const LocaleTable table = make_table();
    MessageCatalogConfig config;
    config.messages = std::span<const MessageEntry>{kEntries};
    config.default_locale = "en";
    auto catalog = MessageCatalog::create(config, table);
    if (!expect(catalog.has_value(), "catalog builds")) {
        return;
    }
    const FakeRules rules;
    const std::array<MessageArg, 1> one{MessageArg{"count", std::int64_t{1}}};
    const std::array<MessageArg, 1> many{MessageArg{"count", std::int64_t{3}}};
    using tessera::appfw::format_message;
    expect(format_message(*catalog, "orders.count", "en", one, &rules) == "1 order", "en one");
    expect(format_message(*catalog, "orders.count", "de", many, &rules) == "3 Bestellungen",
           "de other");
    // de_AT has no bundle for this id: the chain serves de and the plural still evaluates.
    expect(format_message(*catalog, "orders.count", "de_AT", one, &rules) == "1 Bestellung",
           "fallback chain feeds the formatter");
    expect(format_message(*catalog, "orders.plain", "de", {}, &rules) == "Plain",
           "literal pattern fast path");
    expect(format_message(*catalog, "orders.bad", "en", one, &rules) == "orders.bad",
           "an unparsable pattern shows the visible id");
    expect(format_message(*catalog, "orders.count", "en", {}, &rules) == "orders.count",
           "a missing argument shows the visible id");
    expect(format_message(*catalog, "nope", "en", {}, &rules) == "nope", "unknown id");
}

} // namespace

int run_message_format_tests() {
    substitution_and_quoting();
    plural_forms();
    ordinal_select_and_nesting();
    rejected_forms_and_format_errors();
    catalog_hookup();
    return g_failures;
}

} // namespace i18n_test
