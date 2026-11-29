// SPDX-License-Identifier: MIT
//
// MessageFormat number and date/time styles from the compiled CLDR subset tables (issue #1084;
// docs/design/message-format.md section 8). Deterministic: explicit patterns, locales and epoch
// seconds, no OS locale, no clock, no ICU data pack.

#include "appfw_i18n_test_support.hpp"
#include "tessera/appfw/message_format.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace i18n_test {
namespace {

using tessera::appfw::MessageArgument;
using tessera::appfw::MessageErrorCode;
using tessera::appfw::ParsedMessage;

std::string render(std::string_view pattern, std::string_view locale,
                   std::vector<MessageArgument> arguments) {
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

std::string num(std::string_view pattern, std::string_view locale, double value) {
    return render(pattern, locale, {{"n", value}});
}

std::string when(std::string_view pattern, std::string_view locale, std::int64_t seconds) {
    return render(pattern, locale, {{"t", seconds}});
}

void grouping_and_separators() {
    expect(num("{n, number}", "en", 1234567.891) == "1,234,567.891", "en grouping");
    expect(num("{n, number}", "en", 1234.5678) == "1,234.568", "at most three fraction digits");
    expect(num("{n, number}", "en", 4.0) == "4", "whole numbers have no fraction");
    expect(num("{n, number}", "en", -1234.5) == "-1,234.5", "negative");
    expect(num("{n, number}", "en_US", 1000.0) == "1,000", "underscore tag");
    expect(num("{n, number}", "de", 1234567.5) == "1.234.567,5", "de swaps the separators");
    expect(num("{n, number}", "fr", 1234567.5) == "1\u202f234\u202f567,5", "fr narrow nbsp");
    expect(num("{n, number}", "ru", 1234.5) == "1\u00a0234,5", "ru nbsp");
    expect(num("{n, number}", "es", 1234.0) == "1234", "es minimum grouping digits is two");
    expect(num("{n, number}", "es", 12345.0) == "12.345", "es groups from five digits");
    expect(num("{n, number}", "en-IN", 1234567.0) == "12,34,567", "Indian grouping by region");
    expect(num("{n, number}", "hi", 123456.0) == "1,23,456", "Indian grouping by language");
    expect(num("{n, number}", "xx", 1234.0) == "1,234", "unknown language uses root separators");
    expect(num("{n, number, integer}", "en", 1234.5) == "1,234", "integer rounds half to even");
    expect(num("{n, number, integer}", "en", 3.5) == "4", "integer half-even up");
    expect(num("{n, number, ::group-off}", "en", 1234567.0) == "1234567", "group-off");
    expect(num("{n, number}", "en", -0.0001) == "0", "negative zero after rounding has no sign");
    expect(render("{n}", "de", {{"n", 1234.5}}) == "1234.5", "a plain argument stays unformatted");
}

void percent_and_precision() {
    expect(num("{n, number, percent}", "en", 0.256) == "26%", "en percent");
    expect(num("{n, number, percent}", "de", 0.5) == "50\u00a0%", "de percent gap");
    expect(num("{n, number, percent}", "fr", 0.5) == "50\u202f%", "fr percent gap");
    expect(num("{n, number, percent}", "tr", 0.5) == "%50", "tr percent prefix");
    expect(num("{n, number, ::percent .0}", "en", 0.256) == "25.6%", "percent with precision");
    expect(num("{n, number, ::.00}", "en", 2.0) == "2.00", "required fraction zeros");
    expect(num("{n, number, ::.0##}", "en", 2.5) == "2.5", "optional digits trimmed");
    expect(num("{n, number, ::.0##}", "en", 2.12345) == "2.123", "optional digits capped");
    expect(num("{n, number, ::precision-integer}", "en", 9.9) == "10", "precision-integer");
}

void currency() {
    expect(num("{n, number, ::currency/USD}", "en", 1234.5) == "$1,234.50", "en USD");
    expect(num("{n, number, ::currency/EUR}", "de", 1234.5) == "1.234,50\u00a0\u20ac",
           "de EUR suffix");
    expect(num("{n, number, ::currency/EUR}", "fr", 1234.5) == "1\u202f234,50\u00a0\u20ac",
           "fr EUR suffix");
    expect(num("{n, number, ::currency/JPY}", "ja", 1234.0) == "\u00a51,234",
           "JPY has no fraction");
    expect(num("{n, number, ::currency/CHF}", "en", 5.0) == "CHF\u00a05.00",
           "alphabetic symbol gap");
    expect(num("{n, number, ::currency/USD}", "fr", 3.0) == "3,00\u00a0$US", "fr USD symbol");
    expect(num("{n, number, ::currency/BRL}", "pt", 12.5) == "R$\u00a012,50", "pt spaced prefix");
    expect(num("{n, number, ::currency/XTS}", "en", 1.0) == "XTS\u00a01.00",
           "unknown code is shown");
    expect(num("{n, number, ::currency/EUR .0}", "en", 1.26) == "\u20ac1.3",
           "explicit precision wins");
}

void dates_and_times() {
    constexpr std::int64_t kT = 1700000000; // 2023-11-14 22:13:20 UTC, a Tuesday
    expect(when("{t, date}", "en", 0) == "Jan 1, 1970", "default date style is medium");
    expect(when("{t, date, short}", "en", 0) == "1/1/70", "en short");
    expect(when("{t, date, full}", "en", kT) == "Tuesday, November 14, 2023", "en full");
    expect(when("{t, date, long}", "en", kT) == "November 14, 2023", "en long");
    expect(when("{t, date, medium}", "en", kT) == "Nov 14, 2023", "en medium");
    expect(when("{t, date, short}", "de", kT) == "14.11.23", "de short");
    expect(when("{t, date, full}", "de", kT) == "Dienstag, 14. November 2023", "de full");
    expect(when("{t, date, medium}", "fr", kT) == "14 nov. 2023", "fr medium");
    expect(when("{t, date, full}", "fr", kT) == "mardi 14 novembre 2023", "fr full");
    expect(when("{t, date, long}", "es", kT) == "14 de noviembre de 2023", "es long");
    expect(when("{t, date, full}", "es", kT) == "martes, 14 de noviembre de 2023", "es full");
    expect(when("{t, date, short}", "xx", kT) == "2023-11-14", "root numeric date");
    expect(when("{t, date, full}", "en", -86400) == "Wednesday, December 31, 1969",
           "before the epoch");
    expect(when("{t, date, short}", "en", 951782400) == "2/29/00", "leap day");
    expect(when("{t, time, short}", "en", kT) == "10:13\u202fPM", "en time short");
    expect(when("{t, time, medium}", "en", kT) == "10:13:20\u202fPM", "en time medium");
    expect(when("{t, time, short}", "en", 0) == "12:00\u202fAM", "midnight is 12 AM");
    expect(when("{t, time, short}", "de", kT) == "22:13", "de time");
    expect(when("{t, time, long}", "fr", kT) == "22:13:20 UTC", "long time names the zone");
    expect(when("{t, time}", "es", kT) == "22:13:20", "default time style is medium");
    expect(render("{t, date, short}", "en", {{"t", 86400.9}}) == "1/2/70", "doubles floor");
    expect(render("On {t, date, medium} at {t, time, short}", "en", {{"t", std::int64_t{kT}}}) ==
               "On Nov 14, 2023 at 10:13\u202fPM",
           "inside a larger message");
}

void patterns_and_notations() {
    expect(num("{n, number, #,##0.00}", "en", 1234.5) == "1,234.50", "pattern grouping and zeros");
    expect(num("{n, number, #,##0.00}", "de", 1234.5) == "1.234,50", "pattern uses locale symbols");
    expect(num("{n, number, 0.0#}", "en", 3.14159) == "3.14", "optional fraction digit");
    expect(num("{n, number, 000}", "en", 7.0) == "007", "minimum integer digits");
    expect(num("{n, number, #.##}", "en", 0.5) == ".5", "no integer digit when min is zero");
    expect(num("{n, number, #}", "en", 0.4) == "0", "bare hash rounds");
    expect(num("{n, number, 0000.0}", "en", 12.0) == "0012.0", "padded with fraction");
    expect(num("{n, number, #,##0.0%}", "en", 0.1234) == "12.3%", "percent in a pattern");
    expect(num("{n, number, #,##0%}", "de", 0.5) == "50\u00a0%", "pattern percent uses locale gap");
    expect(num("{n, number, 0.0 kg}", "en", 2.0) == "2.0 kg", "literal suffix");
    expect(num("{n, number, #,##0.00}", "en", -5.0) == "-5.00", "sign before the digits");
    expect(num("{n, number, ::compact-short}", "en", 999.0) == "999", "compact below 1000");
    expect(num("{n, number, ::compact-short}", "en", 1234.0) == "1.2K", "compact K");
    expect(num("{n, number, ::compact-short}", "en", 12345.0) == "12K", "compact two digits");
    expect(num("{n, number, ::compact-short}", "en", 999999.0) == "1M", "compact carries");
    expect(num("{n, number, ::compact-short}", "en", 2500000.0) == "2.5M", "compact M");
    expect(num("{n, number, ::compact-short}", "en", 3.2e9) == "3.2B", "compact B");
    expect(num("{n, number, ::compact-short}", "en", 1.5e12) == "1.5T", "compact T");
    expect(num("{n, number, ::compact-short}", "en", 0.0) == "0", "compact zero");
    expect(num("{n, number, ::compact-short}", "en", 0.123) == "0.12", "compact below one");
    expect(num("{n, number, ::compact-short}", "en", -1500.0) == "-1.5K", "compact negative");
    expect(num("{n, number, ::compact-long}", "en", 1500.0) == "1.5 thousand", "en long");
    expect(num("{n, number, ::compact-long}", "en", 2e6) == "2 million", "en long million");
    expect(num("{n, number, ::compact-short}", "de", 12345.0) == "12.345", "de has no thousand");
    expect(num("{n, number, ::compact-short}", "de", 2.5e6) == "2,5\u00a0Mio.", "de Mio.");
    expect(num("{n, number, ::compact-short}", "fr", 1500.0) == "1,5\u00a0k", "fr k");
    expect(num("{n, number, ::compact-short}", "es", 3000.0) == "3\u00a0mil", "es mil");
    expect(num("{n, number, ::compact-short}", "xx", 4000.0) == "4K", "root K");
    expect(num("{n, number, ::compact-short currency/USD}", "en", 1500.0) == "$1.5K",
           "compact currency");
    expect(num("{n, number, ::scientific}", "en", 123456.0) == "1.235E5", "scientific");
    expect(num("{n, number, ::scientific}", "de", 0.00123) == "1,23E-3", "scientific negative exp");
    expect(num("{n, number, ::scientific}", "en", 0.0) == "0E0", "scientific zero");
    expect(num("{n, number, ::scientific}", "en", 9.9999) == "1E1", "scientific carry");
    expect(num("{n, number}", "de-CH", 1234567.5) == "1\u2019234\u2019567.5", "de-CH separators");
    expect(num("{n, number, ::currency/CHF}", "de-CH", 1234.5) == "CHF\u00a01\u2019234.50",
           "de-CH currency");
    expect(num("{n, number, percent}", "de-CH", 0.5) == "50%", "de-CH percent");
    expect(num("{n, number}", "de-AT", 1234.5) == "1\u00a0234,5", "de-AT separators");
    expect(num("{n, number}", "pt-PT", 1234.0) == "1234", "pt-PT minimum grouping");
    expect(num("{n, number}", "pt-PT", 12345.0) == "12\u00a0345", "pt-PT group");
    expect(num("{n, number, ::currency/EUR}", "pt-PT", 12.5) == "12,50\u00a0\u20ac",
           "pt-PT currency suffix");
    expect(num("{n, number}", "pt-BR", 1234.5) == "1.234,5", "pt-BR keeps the language row");
    expect(num("{n, number}", "es-MX", 1234.5) == "1,234.5", "es-MX separators");
}

void more_date_locales() {
    constexpr std::int64_t kT = 1700000000; // 2023-11-14T22:13:20Z
    expect(when("{t, date, full}", "it", kT) == "marted\u00ec 14 novembre 2023", "it full");
    expect(when("{t, date, medium}", "it", kT) == "14 nov 2023", "it medium");
    expect(when("{t, date, short}", "pt", kT) == "14/11/2023", "pt short");
    expect(when("{t, date, long}", "pt-PT", kT) == "14 de novembro de 2023", "pt long");
    expect(when("{t, date, full}", "pt", kT) == "ter\u00e7a-feira, 14 de novembro de 2023",
           "pt full");
    expect(when("{t, date, medium}", "nl", kT) == "14 nov 2023", "nl medium");
    expect(when("{t, date, full}", "nl", kT) == "dinsdag 14 november 2023", "nl full");
    expect(when("{t, date, short}", "ja", kT) == "2023/11/14", "ja short");
    expect(when("{t, date, full}", "ja", kT) == "2023\u5e7411\u670814\u65e5\u706b\u66dc\u65e5",
           "ja full");
    expect(when("{t, date, long}", "zh", kT) == "2023\u5e7411\u670814\u65e5", "zh long");
    expect(when("{t, date, full}", "zh-Hans", kT) == "2023\u5e7411\u670814\u65e5\u661f\u671f\u4e8c",
           "zh full");
    expect(when("{t, time, short}", "ja", kT) == "22:13", "ja time");
    expect(when("{t, time, medium}", "it", kT) == "22:13:20", "it time");
}

// #1172: ru, pl and tr name months and weekdays, ko writes numeric dates and a day period first.
void east_and_slavic_date_locales() {
    constexpr std::int64_t kT = 1700000000; // 2023-11-14T22:13:20Z, a Tuesday
    expect(when("{t, date, short}", "ru", kT) == "14.11.2023", "ru short");
    expect(when("{t, date, medium}", "ru", kT) == "14 \u043d\u043e\u044f\u0431. 2023 \u0433.",
           "ru medium");
    expect(when("{t, date, full}", "ru-RU", kT) ==
               "\u0432\u0442\u043e\u0440\u043d\u0438\u043a, 14 "
               "\u043d\u043e\u044f\u0431\u0440\u044f 2023 \u0433.",
           "ru full uses the genitive month");
    expect(when("{t, date, short}", "pl", kT) == "14.11.2023", "pl short");
    expect(when("{t, date, medium}", "pl", kT) == "14 lis 2023", "pl medium");
    expect(when("{t, date, full}", "pl", kT) == "wtorek, 14 listopada 2023", "pl full");
    expect(when("{t, date, medium}", "tr", kT) == "14 Kas 2023", "tr medium");
    expect(when("{t, date, full}", "tr", kT) == "14 Kas\u0131m 2023 Sal\u0131", "tr full");
    expect(when("{t, date, short}", "ko", kT) == "23. 11. 14.", "ko short");
    expect(when("{t, date, medium}", "ko", kT) == "2023. 11. 14.", "ko medium");
    expect(when("{t, date, full}", "ko-KR", kT) ==
               "2023\ub144 11\uc6d4 14\uc77c \ud654\uc694\uc77c",
           "ko full");
    expect(when("{t, time, short}", "ko", kT) == "\uc624\ud6c4 10:13", "ko day period first");
    expect(when("{t, time, short}", "ru", kT) == "22:13", "ru 24-hour time");
    // 1699963200 is 12:00 UTC: noon is the pm of a 12-hour clock.
    expect(when("{t, time, short}", "ko", 1699963200) == "\uc624\ud6c4 12:00", "ko noon");
    expect(when("{t, time, short}", "en", 1699963200) == "12:00\u202fPM", "en noon");
}

void errors() {
    auto code = [](std::string_view pattern) {
        auto parsed = ParsedMessage::parse(pattern);
        return parsed ? MessageErrorCode::TooLarge : parsed.error().code;
    };
    expect(code("{n, number, bogus}") == MessageErrorCode::UnknownArgumentType, "number style");
    expect(code("{n, number, ::currency/eur}") == MessageErrorCode::UnknownArgumentType,
           "lower-case currency");
    expect(code("{n, number, #,##0.0#0}") == MessageErrorCode::UnknownArgumentType,
           "optional before required fraction digit");
    expect(code("{n, number, #0#}") == MessageErrorCode::UnknownArgumentType, "bad integer part");
    expect(code("{n, number, 0;-0}") == MessageErrorCode::UnknownArgumentType, "subpattern");
    expect(code("{n, number, 0E0}") == MessageErrorCode::UnknownArgumentType, "exponent pattern");
    expect(code("{n, number, ::.#0}") == MessageErrorCode::UnknownArgumentType, "bad precision");
    expect(code("{t, date, bogus}") == MessageErrorCode::UnknownArgumentType, "date style");
    expect(code("{t, time, ::hm}") == MessageErrorCode::UnknownArgumentType, "time skeleton");
    expect(code("{t, date, short") == MessageErrorCode::UnbalancedBrace, "unterminated");
    expect(render("{t, date}", "en", {{"t", std::string_view("x")}}) ==
               "<format error: argument type mismatch>",
           "date over a string");
    expect(render("{n, number, percent}", "en", {{"n", std::string_view("x")}}) ==
               "<format error: argument type mismatch>",
           "number style over a string");
    expect(render("{t, date}", "en", {{"t", 1e15}}) == "<format error: argument type mismatch>",
           "out of range date");
    expect(render("{t, date}", "en", {}) == "<format error: missing argument>", "missing");
}

} // namespace

int run_data_tests() {
    grouping_and_separators();
    percent_and_precision();
    currency();
    dates_and_times();
    patterns_and_notations();
    more_date_locales();
    east_and_slavic_date_locales();
    errors();
    return 0;
}

} // namespace i18n_test
