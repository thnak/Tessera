// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): host-seamed interpreter standard-library calls — `Math.random`,
// `Date` over the injected `Clock`, and `Intl` formatting over the installed locale callbacks.
// Nothing here reads the wall clock, the OS locale or an unseeded random source: a null clock is
// epoch 0, an absent locale callback uses the deterministic fallback documented in
// docs/specs/ir-v1-expr.md section 4.7, and the default random stream is SplitMix64(seed 0).

#include "stdlib_internal.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/runtime/clock.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval {
namespace {

using detail::arity;
using detail::fail;
using detail::type_error;

} // namespace

std::optional<std::expected<Value, EvalError>>
Evaluator::eval_stdlib_call(std::string_view name, std::span<const Value> args, std::size_t depth) {
    const std::size_t max_bytes = budget_.max_value_bytes;
    // Pure calls first; `nullopt` from every category means the name belongs to a host category.
    auto pure = detail::call_stdlib_pure(name, args, max_bytes);
    if (!pure) {
        return std::unexpected(std::move(pure.error()));
    }
    if (pure->has_value()) {
        if (auto charged = charge_steps((*pure)->extra_steps); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        return std::move((*pure)->value);
    }
    if (auto collection = detail::call_collection_stdlib(*this, name, args, depth)) {
        if (!*collection) {
            return std::unexpected(std::move(collection->error()));
        }
        if (name == "arraySlice" || name == "arrayFrom" || name == "arraySort") {
            const List* result = (*collection)->as_list();
            if (result != nullptr) {
                if (auto charged = charge_steps(result->size()); !charged) {
                    return std::unexpected(std::move(charged.error()));
                }
            }
        }
        return std::move(**collection);
    }
    if (name == "mathRandom") {
        if (!args.empty()) {
            return arity(name, "no arguments");
        }
        double value = 0.0;
        if (random_source_ != nullptr) {
            value = random_source_(random_context_);
            if (!std::isfinite(value) || value < 0.0 || value >= 1.0) {
                return fail("TESSERA_IR_EVAL_TYPE",
                            "the random source returned a value outside [0, 1)");
            }
        } else {
            random_state_ += 0x9E3779B97F4A7C15ULL;
            std::uint64_t z = random_state_;
            z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
            z = z ^ (z >> 31U);
            value = static_cast<double>(z >> 11U) * (1.0 / 9007199254740992.0);
        }
        return Value::of_float(value);
    }
    const auto now_ms = [this]() {
        return clock_ != nullptr ? clock_->now_seconds() * 1000.0 : 0.0;
    };
    if (name == "dateNow") {
        if (!args.empty()) {
            return arity(name, "no arguments");
        }
        return Value::of_float(detail::date_time_clip(now_ms()));
    }
    if (name == "dateFromMillis") {
        if (args.size() > 1) {
            return arity(name, "an optional epoch-millisecond time");
        }
        double ms = now_ms();
        if (args.size() == 1) {
            if (const DateValue* date = args[0].as_date()) {
                ms = date->epoch_ms;
            } else if (args[0].is_number()) {
                ms = args[0].number();
            } else if (const std::string* text = args[0].as_string()) {
                // `new Date("...")`: parse ISO text (UTC when no zone), invalid gives NaN.
                const std::optional<double> parsed = detail::date_parse_iso(*text);
                ms = parsed.has_value() ? *parsed : std::numeric_limits<double>::quiet_NaN();
            } else {
                return type_error(name, "a number, string or Date");
            }
        }
        return Value::of_date(DateValue{detail::date_time_clip(ms)});
    }
    if (name == "dateFromString") {
        if (args.size() != 1) {
            return arity(name, "one string");
        }
        const std::string* text = args[0].as_string();
        if (text == nullptr) {
            return type_error(name, "a string");
        }
        const std::optional<double> parsed = detail::date_parse_iso(*text);
        return Value::of_date(
            DateValue{parsed.has_value() ? *parsed : std::numeric_limits<double>::quiet_NaN()});
    }
    if (name == "dateFromFields" || name == "dateUtc") {
        if (args.size() < 2 || args.size() > 7) {
            return arity(name, "a year, a zero-based month and optional day/hour/minute/second/ms");
        }
        std::array<double, 7> fields = {0, 0, 1, 0, 0, 0, 0};
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (!args[i].is_number()) {
                return type_error(name, "numbers");
            }
            fields[i] = args[i].number();
        }
        const double ms = detail::date_from_fields(fields[0], fields[1] + 1.0, fields[2], fields[3],
                                                   fields[4], fields[5], fields[6]);
        if (name == "dateUtc") {
            return Value::of_float(ms);
        }
        return Value::of_date(DateValue{ms});
    }
    if (name == "dateParse") {
        if (args.size() != 1) {
            return arity(name, "one string");
        }
        const std::string* text = args[0].as_string();
        if (text == nullptr) {
            return type_error(name, "a string");
        }
        const std::optional<double> parsed = detail::date_parse_iso(*text);
        return Value::of_float(parsed.value_or(std::numeric_limits<double>::quiet_NaN()));
    }
    if (name == "dateToISOString") {
        if (args.size() != 1) {
            return arity(name, "one Date");
        }
        auto iso = detail::date_iso_string(args[0]);
        if (!iso) {
            return std::unexpected(std::move(iso.error()));
        }
        return Value::of_string(std::move(*iso));
    }
    if (name == "dateToJSON") {
        if (args.size() != 1) {
            return arity(name, "one Date");
        }
        if (args[0].is_null()) {
            return Value::null();
        }
        const DateValue* date = args[0].as_date();
        if (date == nullptr) {
            return type_error(name, "a Date");
        }
        if (!detail::date_time_valid(date->epoch_ms)) {
            return Value::null();
        }
        auto iso = detail::date_iso_string(args[0]);
        if (!iso) {
            return std::unexpected(std::move(iso.error()));
        }
        return Value::of_string(std::move(*iso));
    }
    if (name == "dateGetTime" || name == "dateGetUTCFullYear" || name == "dateGetUTCMonth" ||
        name == "dateGetUTCDate" || name == "dateGetUTCDay" || name == "dateGetUTCHours" ||
        name == "dateGetUTCMinutes" || name == "dateGetUTCSeconds" ||
        name == "dateGetUTCMilliseconds" || name == "dateGetTimezoneOffset") {
        if (args.size() != 1) {
            return arity(name, "one Date");
        }
        const DateValue* date = args[0].as_date();
        if (date == nullptr) {
            return type_error(name, "a Date");
        }
        if (!detail::date_time_valid(date->epoch_ms)) {
            return Value::of_float(std::numeric_limits<double>::quiet_NaN());
        }
        if (name == "dateGetTime") {
            return Value::of_float(detail::date_time_clip(date->epoch_ms));
        }
        if (name == "dateGetTimezoneOffset") {
            return Value::of_int(0);
        }
        const detail::DateParts parts = detail::date_split(date->epoch_ms);
        if (name == "dateGetUTCFullYear") {
            return Value::of_int(static_cast<std::int32_t>(parts.year));
        }
        if (name == "dateGetUTCMonth") {
            return Value::of_int(static_cast<std::int32_t>(parts.month - 1));
        }
        if (name == "dateGetUTCDate") {
            return Value::of_int(static_cast<std::int32_t>(parts.day));
        }
        if (name == "dateGetUTCDay") {
            return Value::of_int(static_cast<std::int32_t>(parts.weekday));
        }
        if (name == "dateGetUTCHours") {
            return Value::of_int(static_cast<std::int32_t>(parts.hour));
        }
        if (name == "dateGetUTCMinutes") {
            return Value::of_int(static_cast<std::int32_t>(parts.minute));
        }
        if (name == "dateGetUTCSeconds") {
            return Value::of_int(static_cast<std::int32_t>(parts.second));
        }
        return Value::of_int(static_cast<std::int32_t>(parts.millisecond));
    }
    if (auto intl = detail::call_intl_stdlib(name, args, locale_, locale_callbacks_)) {
        return intl;
    }
    return std::nullopt;
}

} // namespace tessera::compiler::eval
