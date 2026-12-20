// SPDX-License-Identifier: MIT
//
// ADR-140 section 3.3 (#1798): host-seamed interpreter standard-library calls — `Date` over a
// `ManualClock`, `Intl` through injected locale callbacks and the deterministic fallback,
// `Math.random` under a fixed seed/source, and the budget contract for built-in calls and large
// inputs.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/eval/stdlib.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;

int failures = 0;
using Outcome = std::expected<eval::Value, eval::EvalError>;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpreter_stdlib_host: " << message << "\n";
        ++failures;
    }
}

Outcome run(const ir::Expr& expr, eval::Evaluator& evaluator) {
    eval::Scope scope;
    return evaluator.evaluate(expr, scope);
}

Outcome run(const ir::Expr& expr) {
    eval::Evaluator evaluator;
    return run(expr, evaluator);
}

ir::ExprPtr str(std::string value) {
    return ir::make_literal(std::move(value));
}

ir::ExprPtr integer(int value) {
    return ir::make_literal(std::int64_t{value});
}

ir::ExprPtr real(double value) {
    return ir::make_literal(value);
}

ir::ExprPtr null_value() {
    return ir::make_literal(ir::Null{});
}

template<typename... Args> ir::ExprPtr call(std::string name, Args&&... args) {
    std::vector<ir::ExprPtr> operands;
    (operands.push_back(std::forward<Args>(args)), ...);
    return ir::make_call(std::move(name), std::move(operands));
}

template<typename... Args> ir::ExprPtr list_of(Args&&... args) {
    std::vector<ir::ExprPtr> elements;
    (elements.push_back(std::forward<Args>(args)), ...);
    return ir::make_array(std::move(elements));
}

void expect_string(const ir::ExprPtr& expr, std::string_view expected, std::string_view what) {
    auto value = run(*expr);
    check(value.has_value() && value->as_string() != nullptr && *value->as_string() == expected,
          std::string(what) + " expected `" + std::string(expected) + "`");
}

void expect_error(const ir::ExprPtr& expr, std::string_view code, std::string_view what) {
    auto value = run(*expr);
    check(!value.has_value() && value.error().code == code,
          std::string(what) + " expected error " + std::string(code));
}

void expect_error(eval::Evaluator& evaluator, const ir::ExprPtr& expr, std::string_view code,
                  std::string_view what) {
    auto value = run(*expr, evaluator);
    check(!value.has_value() && value.error().code == code,
          std::string(what) + " expected error " + std::string(code));
}

void test_date_over_manual_clock() {
    tessera::runtime::ManualClock clock(1000.0);
    eval::Evaluator evaluator;
    evaluator.set_clock(&clock);
    auto now = run(*call("dateNow"), evaluator);
    check(now && now->as_float() != nullptr && *now->as_float() == 1000000.0,
          "Date.now reads the injected ManualClock");
    clock.advance(1.5);
    auto later = run(*call("dateNow"), evaluator);
    check(later && later->as_float() != nullptr && *later->as_float() == 1001500.0,
          "Date.now follows ManualClock::advance");
    auto from_now = run(*call("dateFromMillis"), evaluator);
    check(from_now && from_now->as_date() != nullptr && from_now->as_date()->epoch_ms == 1001500.0,
          "new Date() reads the injected clock");
    eval::Evaluator stopped;
    auto epoch = run(*call("dateFromMillis"), stopped);
    check(epoch && epoch->as_date() != nullptr && epoch->as_date()->epoch_ms == 0.0,
          "no clock means epoch 0 for a deterministic Date");

    expect_string(call("dateToISOString", call("dateFromMillis", integer(0))),
                  "1970-01-01T00:00:00.000Z", "epoch toISOString");
    expect_string(call("dateToISOString", call("dateFromString", str("2024-02-29T12:34:56.789Z"))),
                  "2024-02-29T12:34:56.789Z", "ISO string round trip");
    expect_string(call("dateToISOString", call("dateFromString", str("2020-01-02"))),
                  "2020-01-02T00:00:00.000Z", "date-only ISO string is UTC midnight");
    expect_string(call("dateToISOString", call("dateFromString", str("2020-01-01T01:00:00+01:00"))),
                  "2020-01-01T00:00:00.000Z", "ISO offset adjusts to UTC");
    expect_string(
        call("dateToISOString", call("dateFromFields", integer(2024), integer(1), integer(3))),
        "2024-02-03T00:00:00.000Z", "Date.UTC fields use a zero-based month");
    expect_string(call("dateToISOString", call("dateFromFields", integer(70), integer(0))),
                  "1970-01-01T00:00:00.000Z", "two-digit year counts from 1900");
    auto utc = run(*call("dateUtc", integer(2024), integer(0), integer(2)));
    auto fields_time =
        run(*call("dateGetTime", call("dateFromFields", integer(2024), integer(0), integer(2))));
    check(utc && fields_time && utc->number() == fields_time->number(),
          "Date.UTC agrees with the field constructor");
    expect_string(call("dateToISOString", call("dateFromMillis", str("2001-02-03T04:05:06Z"))),
                  "2001-02-03T04:05:06.000Z", "new Date(string) parses ISO text");

    auto year =
        run(*call("dateGetUTCFullYear", call("dateFromString", str("2024-02-29T12:34:56.789Z"))));
    check(year && year->as_int() && *year->as_int() == 2024, "getUTCFullYear");
    auto month =
        run(*call("dateGetUTCMonth", call("dateFromString", str("2024-02-29T12:34:56.789Z"))));
    check(month && month->as_int() && *month->as_int() == 1, "getUTCMonth is zero-based");
    auto day =
        run(*call("dateGetUTCDate", call("dateFromString", str("2024-02-29T12:34:56.789Z"))));
    check(day && day->as_int() && *day->as_int() == 29, "getUTCDate");
    auto weekday =
        run(*call("dateGetUTCDay", call("dateFromString", str("2024-02-29T12:34:56.789Z"))));
    check(weekday && weekday->as_int() && *weekday->as_int() == 4, "getUTCDay Thursday");
    auto millis = run(
        *call("dateGetUTCMilliseconds", call("dateFromString", str("2024-02-29T12:34:56.789Z"))));
    check(millis && millis->as_int() && *millis->as_int() == 789, "getUTCMilliseconds");
    auto zone = run(*call("dateGetTimezoneOffset", call("dateFromMillis", integer(0))));
    check(zone && zone->as_int() && *zone->as_int() == 0, "getTimezoneOffset is 0 (UTC only)");
    expect_string(call("dateToJSON", call("dateFromString", str("2024-02-29T12:34:56.789Z"))),
                  "2024-02-29T12:34:56.789Z", "toJSON of a valid Date");
    auto invalid_json = run(*call("dateToJSON", call("dateFromString", str("not a date"))));
    check(invalid_json && invalid_json->is_null(), "toJSON of an invalid Date is null");
    auto invalid_nan = run(*call("dateGetTime", call("dateFromString", str("not a date"))));
    check(invalid_nan && invalid_nan->is_number() && std::isnan(invalid_nan->number()),
          "invalid Date getTime is NaN");
    expect_error(call("dateToISOString", call("dateFromString", str("bad"))),
                 "TESSERA_IR_EVAL_RANGE", "toISOString of an invalid Date");
}

struct LocaleRecorder {
    std::string locale;
    double value = 0.0;
    eval::NumberFormatOptions options;
    double date_seconds = 0.0;
    eval::DateTimeFormatOptions date_options;
    int number_calls = 0;
    int date_calls = 0;
};

std::string record_number(void* context, double value, std::string_view locale,
                          const eval::NumberFormatOptions& options) {
    auto* recorder = static_cast<LocaleRecorder*>(context);
    recorder->locale = std::string(locale);
    recorder->value = value;
    recorder->options = options;
    ++recorder->number_calls;
    return "NUM(" + std::string(locale) + ")";
}

std::optional<std::string> record_date(void* context, double unix_seconds, std::string_view locale,
                                       const eval::DateTimeFormatOptions& options) {
    auto* recorder = static_cast<LocaleRecorder*>(context);
    recorder->locale = std::string(locale);
    recorder->date_seconds = unix_seconds;
    recorder->date_options = options;
    ++recorder->date_calls;
    return "DATE(" + std::string(locale) + ")";
}

std::optional<std::string> decline_date(void*, double, std::string_view,
                                        const eval::DateTimeFormatOptions&) {
    return std::nullopt;
}

ir::ExprPtr options(std::string key, ir::ExprPtr value) {
    return call("objectOf", str(std::move(key)), std::move(value));
}

void test_intl_and_locale_callbacks() {
    expect_string(call("intlFormatNumber", real(1234.5)), "1,234.5", "default number fallback");
    expect_string(
        call("intlFormatNumber", real(0.25), null_value(), options("style", str("percent"))), "25%",
        "percent fallback");
    expect_string(
        call("intlFormatNumber", real(12.5), str("en-US"),
             call("objectOf", str("style"), str("currency"), str("currency"), str("USD"))),
        "USD 12.50", "currency fallback");
    expect_string(call("intlFormatNumber", real(1234.0), null_value(),
                       options("useGrouping", ir::make_literal(false))),
                  "1234", "grouping off");
    expect_string(call("intlFormatNumber", real(1.26), null_value(),
                       options("maximumFractionDigits", integer(1))),
                  "1.3", "maximumFractionDigits rounds");
    expect_string(call("intlFormatNumber", real(1.5), null_value(),
                       options("minimumFractionDigits", integer(2))),
                  "1.50", "minimumFractionDigits pads");
    expect_error(
        call("intlFormatNumber", real(1.0), null_value(), options("style", str("currency"))),
        "TESSERA_IR_EVAL_RANGE", "currency style needs a code");
    expect_error(call("intlFormatNumber", real(1.0), null_value(),
                      call("objectOf", str("minimumFractionDigits"), integer(3),
                           str("maximumFractionDigits"), integer(1))),
                 "TESSERA_IR_EVAL_RANGE", "min fraction exceeds max");

    expect_string(call("intlFormatDate", call("dateFromMillis", integer(0))), "Jan 1, 1970",
                  "default date fallback");
    expect_string(call("intlFormatDate", call("dateFromMillis", integer(0)), null_value(),
                       options("dateStyle", str("short"))),
                  "1/1/1970", "short date fallback");
    expect_string(call("intlFormatDate", call("dateFromString", str("1970-01-02T03:04:05Z")),
                       null_value(),
                       call("objectOf", str("dateStyle"), str("full"), str("timeStyle"),
                            str("short"), str("timeZone"), str("UTC"))),
                  "Friday, January 2, 1970, 03:04", "full date and short time fallback");
    expect_error(call("intlFormatDate", call("dateFromMillis", integer(0)), null_value(),
                      options("timeZone", str("America/New_York"))),
                 "TESSERA_IR_EVAL_UNSUPPORTED", "non-UTC time zone");
    expect_error(call("intlFormatDate", call("dateFromString", str("bad"))),
                 "TESSERA_IR_EVAL_RANGE", "invalid Date in Intl");

    LocaleRecorder recorder;
    eval::Evaluator evaluator;
    evaluator.set_locale("fr_FR");
    eval::LocaleCallbacks callbacks;
    callbacks.context = &recorder;
    callbacks.format_number = &record_number;
    callbacks.format_date_time = &record_date;
    evaluator.set_locale_callbacks(callbacks);
    auto number =
        run(*call("intlFormatNumber", real(12.5), str("de_DE"),
                  call("objectOf", str("style"), str("percent"), str("currency"), str(""))),
            evaluator);
    check(number && number->as_string() && *number->as_string() == "NUM(de_DE)",
          "Intl.NumberFormat uses the injected callback");
    check(recorder.number_calls == 1 && recorder.locale == "de_DE" && recorder.value == 12.5 &&
              recorder.options.kind == eval::NumberFormatOptions::Kind::Percent,
          "the number callback receives locale, value and parsed options");
    auto date = run(*call("intlFormatDate", call("dateFromMillis", integer(1500)), null_value(),
                          options("timeStyle", str("short"))),
                    evaluator);
    check(date && date->as_string() && *date->as_string() == "DATE(fr_FR)",
          "Intl.DateTimeFormat defaults to the evaluator locale and callback");
    check(recorder.date_calls == 1 && recorder.locale == "fr_FR" && recorder.date_seconds == 1.5 &&
              recorder.date_options.time,
          "the date callback receives seconds, locale and time option");
    eval::LocaleCallbacks declining = callbacks;
    declining.format_date_time = &decline_date;
    evaluator.set_locale_callbacks(declining);
    auto fell_back = run(*call("intlFormatDate", call("dateFromMillis", integer(0))), evaluator);
    check(fell_back && fell_back->as_string() && *fell_back->as_string() == "Jan 1, 1970",
          "a declining date callback falls back deterministically");
}

struct RandomRecorder {
    double value = 0.5;
    int calls = 0;
};

double record_random(void* context) {
    auto* recorder = static_cast<RandomRecorder*>(context);
    ++recorder->calls;
    return recorder->value;
}

void test_random_seed_and_source() {
    eval::Evaluator first;
    first.set_random_seed(12345);
    auto a1 = run(*call("mathRandom"), first);
    auto a2 = run(*call("mathRandom"), first);
    check(a1 && a1->as_float() && *a1->as_float() >= 0.0 && *a1->as_float() < 1.0 && a2 &&
              a2->as_float() && *a2->as_float() >= 0.0 && *a2->as_float() < 1.0 &&
              *a1->as_float() != *a2->as_float(),
          "a fixed seed gives a deterministic [0,1) stream");
    eval::Evaluator second;
    second.set_random_seed(12345);
    auto b1 = run(*call("mathRandom"), second);
    auto b2 = run(*call("mathRandom"), second);
    check(b1 && b2 && *b1->as_float() == *a1->as_float() && *b2->as_float() == *a2->as_float(),
          "two evaluators with the same seed agree");
    eval::Evaluator other;
    other.set_random_seed(54321);
    auto c1 = run(*call("mathRandom"), other);
    check(c1 && *c1->as_float() != *a1->as_float(), "a different seed gives a different stream");

    RandomRecorder recorder;
    eval::Evaluator sourced;
    sourced.set_random_source(&record_random, &recorder);
    auto value = run(*call("mathRandom"), sourced);
    check(value && value->as_float() && *value->as_float() == 0.5 && recorder.calls == 1,
          "a host random source is used when installed");
    recorder.value = 1.5;
    expect_error(sourced, call("mathRandom"), "TESSERA_IR_EVAL_TYPE",
                 "random source outside [0,1) is refused");
}

ir::ExprPtr repeated_text(int count) {
    return call("stringRepeat", str("abcdefghij"), integer(count));
}

ir::ExprPtr int_list(int count) {
    std::vector<ir::ExprPtr> values;
    values.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        values.push_back(integer(count - i));
    }
    return ir::make_array(std::move(values));
}

ir::ExprPtr literal_template(int parts, std::string_view piece = "x") {
    std::vector<ir::TemplatePart> pieces;
    pieces.reserve(static_cast<std::size_t>(parts));
    for (int i = 0; i < parts; ++i) {
        pieces.push_back(ir::TemplatePart{std::string(piece), nullptr});
    }
    return ir::make_template(std::move(pieces));
}

std::string nested_json(int depth) {
    std::string text;
    text.reserve(static_cast<std::size_t>(depth) * 2 + 1);
    for (int i = 0; i < depth; ++i) {
        text.push_back('[');
    }
    text.push_back('0');
    for (int i = 0; i < depth; ++i) {
        text.push_back(']');
    }
    return text;
}

std::string flat_json(int items) {
    std::string text = "[";
    for (int i = 0; i < items; ++i) {
        if (i != 0) {
            text.push_back(',');
        }
        text += "1";
    }
    text.push_back(']');
    return text;
}

void test_stdlib_budget_contract() {
    // The call itself counts one step, the pure argument count adds its elements.
    eval::Evaluator counting;
    auto result = run(*call("mathMax", integer(1), integer(2)), counting);
    check(result && counting.steps() == 3, "mathMax charges one call step and two element steps");
    eval::Evaluator tight;
    eval::Evaluator::Budget budget = eval::Evaluator::Budget{};
    budget.max_steps = 2;
    tight.set_budget(budget);
    expect_error(tight, call("mathMax", integer(1), integer(2)), "TESSERA_IR_EVAL_BUDGET",
                 "mathMax over the step budget");
    check(tight.steps() > budget.max_steps, "a refused step marks the budget spent");

    // Element operations charge per element through the callback.
    eval::Evaluator callback_budget;
    budget = eval::Evaluator::Budget{};
    budget.max_steps = 4;
    callback_budget.set_budget(budget);
    auto mapped = run(*call("arrayMap", list_of(integer(1), integer(2), integer(3)),
                            ir::make_lambda({"x"}, ir::make_ref("x"))),
                      callback_budget);
    check(!mapped && mapped.error().code == "TESSERA_IR_EVAL_BUDGET",
          "a large arrayMap is stopped by the step budget");
    eval::Evaluator no_init;
    no_init.set_budget(eval::Evaluator::Budget{});
    auto numbers =
        run(*call("arrayMap", list_of(integer(1), integer(2), integer(3)),
                  ir::make_lambda({"x"}, ir::make_binary("+", ir::make_ref("x"), integer(1)))),
            no_init);
    check(numbers && numbers->as_list() && numbers->as_list()->size() == 3,
          "stdlib arrayMap runs within the default budget");

    // Large collections, templates and JSON trees stop at the budget rather than running away.
    eval::Evaluator large_sort;
    budget = eval::Evaluator::Budget{};
    budget.max_steps = 8;
    large_sort.set_budget(budget);
    expect_error(large_sort, call("arraySort", int_list(256)), "TESSERA_IR_EVAL_BUDGET",
                 "a large arraySort is stopped by the step budget");
    eval::Evaluator large_join;
    budget = eval::Evaluator::Budget{};
    budget.max_steps = 8;
    large_join.set_budget(budget);
    expect_error(large_join, call("arrayJoin", int_list(256), str(",")), "TESSERA_IR_EVAL_BUDGET",
                 "a large arrayJoin is stopped by the step budget");
    eval::Evaluator long_template;
    budget = eval::Evaluator::Budget{};
    budget.max_steps = 8;
    long_template.set_budget(budget);
    expect_error(long_template, literal_template(64), "TESSERA_IR_EVAL_BUDGET",
                 "a long template is stopped by the step budget");
    eval::Evaluator wide_template;
    budget = eval::Evaluator::Budget{};
    budget.max_value_bytes = 32;
    wide_template.set_budget(budget);
    expect_error(wide_template, literal_template(64), "TESSERA_IR_EVAL_BUDGET",
                 "a long template is stopped by the byte budget");
    eval::Evaluator deep_json;
    expect_error(deep_json, call("jsonParse", str(nested_json(200))), "TESSERA_IR_EVAL_JSON",
                 "deep JSON stops at the nesting cap");
    eval::Evaluator long_json;
    budget = eval::Evaluator::Budget{};
    budget.max_steps = 8;
    long_json.set_budget(budget);
    expect_error(long_json, call("jsonParse", str(flat_json(512))), "TESSERA_IR_EVAL_BUDGET",
                 "a long JSON token stream is stopped by the step budget");

    // Large results are refused before they are built.
    eval::Evaluator bytes;
    budget = eval::Evaluator::Budget{};
    budget.max_value_bytes = 64;
    bytes.set_budget(budget);
    expect_error(bytes, repeated_text(1000), "TESSERA_IR_EVAL_BUDGET",
                 "stringRepeat refuses an oversized result");
    expect_error(
        bytes,
        call("arrayJoin",
             list_of(str("aaaaaaaaaa"), str("aaaaaaaaaa"), str("aaaaaaaaaa"), str("aaaaaaaaaa")),
             str("aaaaaaaaaa")),
        "TESSERA_IR_EVAL_BUDGET", "arrayJoin refuses an oversized result");
    expect_error(bytes,
                 call("jsonParse", str("[\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\","
                                       "\"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\"]")),
                 "TESSERA_IR_EVAL_BUDGET", "jsonParse refuses an oversized tree");
    expect_error(bytes,
                 call("jsonStringify", list_of(str("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),
                                               str("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"))),
                 "TESSERA_IR_EVAL_BUDGET", "jsonStringify refuses an oversized result");
    expect_error(bytes,
                 call("objectOf", str("long-key-name-terminal"), str("long-value-name-terminal")),
                 "TESSERA_IR_EVAL_BUDGET", "objectOf refuses oversized members");

    // A call result over the byte cap is also refused by the evaluator itself.
    eval::Evaluator small;
    budget = eval::Evaluator::Budget{};
    budget.max_value_bytes = 24;
    small.set_budget(budget);
    expect_error(
        small,
        call("arraySlice", list_of(integer(1), integer(2), integer(3)), integer(0), integer(2)),
        "TESSERA_IR_EVAL_BUDGET", "a call result over max_value_bytes is refused");
    check(small.steps() >= 1, "even a refused call charged a step");
}

} // namespace

int main() {
    test_date_over_manual_clock();
    test_intl_and_locale_callbacks();
    test_random_seed_and_source();
    test_stdlib_budget_contract();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "interpreter_stdlib_host: ok\n";
    return 0;
}
