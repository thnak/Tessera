// SPDX-License-Identifier: MIT
//
// Formatting paths bound to a subtree locale (issue #1613): public number/date/time formatting over
// the compiled CLDR-subset tables and the scope-bound message/number/date reads.

#include "appfw_i18n_test_support.hpp"
#include "tessera/appfw/i18n_format.hpp"
#include "tessera/appfw/i18n_scope.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace i18n_test {
namespace {

using tessera::appfw::DateFormatStyle;
using tessera::appfw::DateTimeFormat;
using tessera::appfw::FormatErrorCode;
using tessera::appfw::LocaleDirection;
using tessera::appfw::LocaleScopeRequest;
using tessera::appfw::LocaleScopeRuntime;
using tessera::appfw::NumberFormat;
using tessera::appfw::NumberFormatKind;
using tessera::ui::Node;

NumberFormat number_format(NumberFormatKind kind = NumberFormatKind::Decimal,
                           std::string_view currency = {}, bool grouping = true,
                           std::optional<std::uint8_t> min_fraction = std::nullopt,
                           std::optional<std::uint8_t> max_fraction = std::nullopt) {
    NumberFormat format;
    format.kind = kind;
    format.currency = currency;
    format.grouping = grouping;
    format.min_fraction_digits = min_fraction;
    format.max_fraction_digits = max_fraction;
    return format;
}

DateTimeFormat date_time_format(bool time = false,
                                DateFormatStyle style = DateFormatStyle::Medium) {
    DateTimeFormat format;
    format.time = time;
    format.style = style;
    return format;
}

std::string format_datetime_text(double seconds, std::string_view locale, DateTimeFormat format) {
    auto formatted = tessera::appfw::format_date_time(seconds, locale, format);
    return formatted ? *formatted : std::string("<error>");
}

void public_number_formatting() {
    using namespace tessera::appfw;
    expect(format_number(1234567.891, "en") == "1,234,567.891", "en grouping and decimals");
    expect(format_number(1234567.891, "de") == "1.234.567,891", "de separators");
    expect(format_number(1234.0, "es") == "1234", "es does not group four digits");
    expect(format_number(1234.0, "en", number_format(NumberFormatKind::Decimal, {}, false)) ==
               "1234",
           "grouping can be turned off");
    expect(format_number(0.256, "en", number_format(NumberFormatKind::Percent)) == "26%",
           "percent default has no fraction digits");
    expect(format_number(0.256, "en",
                         number_format(NumberFormatKind::Percent, {}, true, std::nullopt,
                                       std::uint8_t{1})) == "25.6%",
           "percent precision follows the bound");
    expect(format_number(2.0, "en",
                         number_format(NumberFormatKind::Decimal, {}, true, std::uint8_t{2},
                                       std::uint8_t{2})) == "2.00",
           "fraction bounds follow the fields");
    expect(format_number(1234.5, "en", number_format(NumberFormatKind::Currency, "USD")) ==
               "$1,234.50",
           "USD in en uses the currency's fraction digits");
    expect(format_number(1234.5, "de", number_format(NumberFormatKind::Currency, "EUR")) ==
               "1.234,50\u00a0\u20ac",
           "EUR in de is a suffix");
    expect(format_number(1234.0, "ja", number_format(NumberFormatKind::Currency, "JPY")) ==
               "\u00a51,234",
           "JPY has no fraction digits");
    expect(format_number(5.0, "en", number_format(NumberFormatKind::Currency, "CHF")) ==
               "CHF\u00a05.00",
           "an alphabetic symbol is spaced");
    expect(format_number(1.0, "en", number_format(NumberFormatKind::Currency, "XTS")) ==
               "XTS\u00a01.00",
           "an unknown three-letter code prints itself");
    expect(format_number(2.0, "en", number_format(NumberFormatKind::Currency, "US")) == "2",
           "a malformed currency code falls back to decimal");
    expect(format_number(-0.0, "en") == "0", "negative zero after rounding has no sign");
    expect(format_number(std::numeric_limits<double>::quiet_NaN(), "en") == "NaN", "NaN text");
    expect(format_number(std::numeric_limits<double>::infinity(), "en") == "\u221e",
           "infinity text");
}

void public_date_time_formatting() {
    constexpr double kT = 1700000000; // 2023-11-14 22:13:20 UTC, a Tuesday
    expect(format_datetime_text(kT, "en", {}) == "Nov 14, 2023", "en medium date");
    expect(format_datetime_text(kT, "de", {}) == "14.11.2023", "de medium date");
    expect(format_datetime_text(kT, "en", date_time_format(false, DateFormatStyle::Full)) ==
               "Tuesday, November 14, 2023",
           "en full date");
    expect(format_datetime_text(kT, "en", date_time_format(true, DateFormatStyle::Short)) ==
               "10:13\u202fPM",
           "en short time");
    expect(format_datetime_text(kT, "de", date_time_format(true, DateFormatStyle::Short)) ==
               "22:13",
           "de short time");
    expect(format_datetime_text(kT, "xx", {}) == "2023-11-14", "unknown locale uses root");

    const auto out_of_range = tessera::appfw::format_date_time(1.0e12, "en");
    expect(!out_of_range.has_value() && out_of_range.error().code == FormatErrorCode::OutOfRange,
           "an out-of-range instant is a value error");
    const auto nan =
        tessera::appfw::format_date_time(std::numeric_limits<double>::quiet_NaN(), "en");
    expect(!nan.has_value() && nan.error().code == FormatErrorCode::OutOfRange,
           "a non-finite instant is a value error");
    expect(tessera::appfw::format_error_code_name(FormatErrorCode::OutOfRange) == "out of range",
           "the error has a stable name");
    expect(tessera::appfw::locale_direction_name(LocaleDirection::Auto) == "auto" &&
               tessera::appfw::parse_locale_direction("rtl") == LocaleDirection::RightToLeft &&
               tessera::appfw::parse_locale_direction("ltr") == LocaleDirection::LeftToRight &&
               tessera::appfw::parse_locale_direction("sideways") == LocaleDirection::Auto,
           "the direction prop closed values parse and print");
}

void scope_formatting_uses_the_subtree_locale() {
    Harness harness({"en"});
    LocaleScopeRuntime runtime(harness.service);
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* scope = &root->add_child(std::make_unique<Node>(2));
    Node* child = &scope->add_child(std::make_unique<Node>(3));
    Node* sibling = &root->add_child(std::make_unique<Node>(4));

    expect(runtime.set_scope(*scope, LocaleScopeRequest{"de"}), "the de scope is stored");
    (void)runtime.settle();

    expect(runtime.format_number(*child, 1234.5) == "1.234,5", "the child formats a number in de");
    expect(runtime.format_number(*sibling, 1234.5) == "1,234.5",
           "the sibling formats a number in the app en");
    expect(
        runtime.format_number(*child, 1234.5, number_format(NumberFormatKind::Currency, "EUR")) ==
            "1.234,50\u00a0\u20ac",
        "the child formats currency in de");
    expect(runtime.format_number(*child, 0.5, number_format(NumberFormatKind::Percent)) ==
               "50\u00a0%",
           "the child formats percent with the de gap");
    std::array<tessera::appfw::MessageArgument, 1> number_argument{};
    number_argument[0].name = "n";
    number_argument[0].value = 1234.5;
    expect(runtime.format(*child, "orders.count", number_argument) == "1.234,5",
           "a message number formats with the subtree locale");
    expect(runtime.format(*sibling, "orders.count", number_argument) == "1,234.5",
           "the same message outside the scope uses en");

    constexpr double kT = 1700000000;
    const auto child_date = runtime.format_date_time(*child, kT);
    expect(child_date && *child_date == "14.11.2023", "the child formats a date in de");
    const auto child_time = runtime.format_date_time(*child, kT, date_time_format(true));
    expect(child_time && *child_time == "22:13:20", "the child formats a time in de");
    const auto sibling_date = runtime.format_date_time(*sibling, kT);
    expect(sibling_date && *sibling_date == "Nov 14, 2023", "the sibling formats a date in en");
    const auto sibling_time = runtime.format_date_time(*sibling, kT, date_time_format(true));
    expect(sibling_time && *sibling_time == "10:13:20\u202fPM", "the sibling formats a time in en");
    const auto bad = runtime.format_date_time(*child, 1.0e12);
    expect(!bad.has_value() && bad.error().code == FormatErrorCode::OutOfRange,
           "the scoped date path reports an out-of-range value");

    expect(runtime.set_scope(*scope, LocaleScopeRequest{"ar"}), "ar switches the subtree");
    (void)runtime.settle();
    expect(runtime.format_number(*child, 1234.5) == "1,234.5",
           "an rtl locale still selects its own table (root separators for ar)");
    expect(runtime.resolve(*child).direction == tessera::appfw::TextDirection::RightToLeft,
           "the direction is part of the same scope");
}

} // namespace

int run_scope_format_tests() {
    const int before = g_failures;
    public_number_formatting();
    public_date_time_formatting();
    scope_formatting_uses_the_subtree_locale();
    return g_failures - before;
}

} // namespace i18n_test
