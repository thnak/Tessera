// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): `Intl.NumberFormat` / `Intl.DateTimeFormat` formatting for the
// interpreter. Uses the installed locale callbacks when present; otherwise a deterministic,
// locale-independent fallback (documented in docs/specs/ir-v1-expr.md section 4.7).

#include "stdlib_internal.hpp"
#include "tessera/compiler/eval/number_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

using detail::arity;
using detail::fail;
using detail::type_error;

const Value* option_member(const Value& options, std::string_view key) {
    if (const JsonValue* json = options.as_json()) {
        return json->kind == JsonValue::Kind::Object ? json->find(key) : nullptr;
    }
    if (const Record* record = options.as_record()) {
        return record->find(key);
    }
    if (const MapValue* map = options.as_map()) {
        return map->find(key);
    }
    return nullptr;
}

bool is_object_like(const Value& options) {
    if (options.is_null()) {
        return true;
    }
    if (options.as_record() != nullptr || options.as_map() != nullptr) {
        return true;
    }
    return detail::is_json_object(options);
}

std::expected<std::optional<double>, EvalError>
numeric_option(const Value& options, std::string_view key, std::string_view name) {
    const Value* found = option_member(options, key);
    if (found == nullptr || found->is_null()) {
        return std::optional<double>(std::nullopt);
    }
    if (!found->is_number()) {
        return type_error(name, "a numeric `" + std::string(key) + "` option");
    }
    return std::optional<double>(found->number());
}

std::expected<std::optional<int>, EvalError>
fraction_option(const Value& options, std::string_view key, std::string_view name) {
    auto number = numeric_option(options, key, name);
    if (!number) {
        return std::unexpected(std::move(number.error()));
    }
    if (!number->has_value()) {
        return std::optional<int>(std::nullopt);
    }
    const double value = **number;
    if (!std::isfinite(value) || value < 0 || value > 20 || std::trunc(value) != value) {
        return fail("TESSERA_IR_EVAL_RANGE", "`" + std::string(name) + "` `" + std::string(key) +
                                                 "` must be an integer 0 to 20");
    }
    return std::optional<int>(static_cast<int>(value));
}

std::string grouped_ascii(std::string digits, bool grouping) {
    if (!grouping || digits.size() <= 3) {
        return digits;
    }
    std::string grouped;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i != 0 && (digits.size() - i) % 3 == 0) {
            grouped.push_back(',');
        }
        grouped.push_back(digits[i]);
    }
    return grouped;
}

std::string fallback_number(double value, const NumberFormatOptions& options,
                            std::string_view name) {
    const int default_min = options.kind == NumberFormatOptions::Kind::Currency ? 2 : 0;
    const int default_max = options.kind == NumberFormatOptions::Kind::Decimal ? 3 : default_min;
    int min_digits = options.min_fraction_digits.value_or(default_min);
    int max_digits = options.max_fraction_digits.value_or(default_max);
    if (!options.min_fraction_digits.has_value() && !options.max_fraction_digits.has_value()) {
        max_digits = std::max(min_digits, default_max);
    } else if (!options.min_fraction_digits.has_value()) {
        min_digits = std::min(min_digits, max_digits);
    } else if (!options.max_fraction_digits.has_value()) {
        max_digits = std::max(min_digits, max_digits);
    }
    const double scaled =
        options.kind == NumberFormatOptions::Kind::Percent ? value * 100.0 : value;
    std::string text;
    if (!std::isfinite(scaled)) {
        text = float_text(scaled);
    } else {
        const bool negative = std::signbit(scaled);
        text = fixed_text(std::fabs(scaled), max_digits);
        const std::size_t dot = text.find('.');
        if (dot != std::string::npos) {
            while (text.size() > dot + 1 && text.back() == '0' &&
                   static_cast<int>(text.size() - dot - 1) > min_digits) {
                text.pop_back();
            }
            if (text.size() == dot + 1 && min_digits == 0) {
                text.pop_back();
            }
        }
        const std::size_t split = text.find('.');
        const std::string whole = text.substr(0, split);
        if (options.grouping) {
            text = grouped_ascii(whole, true) +
                   (split == std::string::npos ? std::string() : text.substr(split));
        }
        if (negative) {
            text.insert(text.begin(), '-');
        }
    }
    if (options.kind == NumberFormatOptions::Kind::Percent) {
        text.push_back('%');
    } else if (options.kind == NumberFormatOptions::Kind::Currency) {
        text = options.currency + " " + text;
    }
    (void)name;
    return text;
}

std::array<std::string_view, 12> month_names(bool short_form) {
    if (short_form) {
        return {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    }
    return {"January", "February", "March",     "April",   "May",      "June",
            "July",    "August",   "September", "October", "November", "December"};
}

std::array<std::string_view, 7> weekday_names(bool short_form) {
    if (short_form) {
        return {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    }
    return {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
}

std::string two_digits(unsigned value) {
    std::string out;
    if (value < 10) {
        out.push_back('0');
    }
    out.append(std::to_string(value));
    return out;
}

std::string fallback_date(double epoch_ms, const DateTimeFormatOptions& options) {
    const detail::DateParts parts = detail::date_split(epoch_ms);
    std::string date;
    const auto pad2 = [](unsigned value) { return two_digits(value); };
    std::string time;
    if (options.time) {
        time = " ";
        if (options.time_style == DateTimeFormatOptions::Style::Short ||
            options.time_style == DateTimeFormatOptions::Style::Medium) {
            time += pad2(parts.hour) + ":" + pad2(parts.minute);
        } else {
            time += pad2(parts.hour) + ":" + pad2(parts.minute) + ":" + pad2(parts.second);
        }
    }
    switch (options.style) {
    case DateTimeFormatOptions::Style::Short:
        date = std::to_string(parts.month) + "/" + std::to_string(parts.day) + "/" +
               std::to_string(parts.year);
        if (options.time) {
            time = ", " + time.substr(1);
        }
        break;
    case DateTimeFormatOptions::Style::Medium:
        date = std::string(month_names(true)[parts.month - 1]) + " " + std::to_string(parts.day) +
               ", " + std::to_string(parts.year);
        if (options.time) {
            time = ", " + time.substr(1);
        }
        break;
    case DateTimeFormatOptions::Style::Long:
        date = std::string(month_names(false)[parts.month - 1]) + " " + std::to_string(parts.day) +
               ", " + std::to_string(parts.year);
        if (options.time) {
            time = ", " + time.substr(1);
        }
        break;
    case DateTimeFormatOptions::Style::Full:
        date = std::string(weekday_names(false)[parts.weekday]) + ", " +
               std::string(month_names(false)[parts.month - 1]) + " " + std::to_string(parts.day) +
               ", " + std::to_string(parts.year);
        if (options.time) {
            time = ", " + time.substr(1);
        }
        break;
    }
    return date + time;
}

} // namespace

std::optional<std::expected<Value, EvalError>> call_intl_stdlib(std::string_view name,
                                                                std::span<const Value> args,
                                                                std::string_view default_locale,
                                                                const LocaleCallbacks& callbacks) {
    if (name == "intlFormatNumber") {
        if (args.empty() || args.size() > 3) {
            return arity(name, "a number, an optional locale and optional options");
        }
        if (!args[0].is_number()) {
            return type_error(name, "a number");
        }
        std::string locale(default_locale);
        if (args.size() >= 2 && !args[1].is_null()) {
            const std::string* tag = args[1].as_string();
            if (tag == nullptr) {
                return type_error(name, "a locale string");
            }
            locale = *tag;
        }
        NumberFormatOptions options;
        if (args.size() == 3 && !args[2].is_null()) {
            if (!is_object_like(args[2])) {
                return type_error(name, "an options object");
            }
            if (const Value* style = option_member(args[2], "style");
                style != nullptr && !style->is_null()) {
                const std::string* text = style->as_string();
                if (text == nullptr) {
                    return type_error(name, "a string style option");
                }
                if (*text == "decimal") {
                    options.kind = NumberFormatOptions::Kind::Decimal;
                } else if (*text == "percent") {
                    options.kind = NumberFormatOptions::Kind::Percent;
                } else if (*text == "currency") {
                    options.kind = NumberFormatOptions::Kind::Currency;
                } else {
                    return fail("TESSERA_IR_EVAL_RANGE",
                                "`intlFormatNumber` style must be decimal, percent or currency");
                }
            }
            if (const Value* currency = option_member(args[2], "currency");
                currency != nullptr && !currency->is_null()) {
                const std::string* text = currency->as_string();
                if (text == nullptr) {
                    return type_error(name, "a string currency option");
                }
                options.currency = *text;
            }
            if (options.kind == NumberFormatOptions::Kind::Currency && options.currency.empty()) {
                return fail("TESSERA_IR_EVAL_RANGE",
                            "`intlFormatNumber` currency style needs a currency code");
            }
            auto min = fraction_option(args[2], "minimumFractionDigits", name);
            if (!min) {
                return std::unexpected(std::move(min.error()));
            }
            auto max = fraction_option(args[2], "maximumFractionDigits", name);
            if (!max) {
                return std::unexpected(std::move(max.error()));
            }
            options.min_fraction_digits = *min;
            options.max_fraction_digits = *max;
            if (options.min_fraction_digits && options.max_fraction_digits &&
                *options.min_fraction_digits > *options.max_fraction_digits) {
                return fail("TESSERA_IR_EVAL_RANGE",
                            "`intlFormatNumber` minimumFractionDigits exceeds "
                            "maximumFractionDigits");
            }
            if (const Value* grouping = option_member(args[2], "useGrouping");
                grouping != nullptr && !grouping->is_null()) {
                if (grouping->as_bool() == nullptr) {
                    return type_error(name, "a bool useGrouping option");
                }
                options.grouping = *grouping->as_bool();
            }
        }
        if (callbacks.format_number != nullptr) {
            std::string formatted =
                callbacks.format_number(callbacks.context, args[0].number(), locale, options);
            return Value::of_string(std::move(formatted));
        }
        return Value::of_string(fallback_number(args[0].number(), options, name));
    }
    if (name == "intlFormatDate") {
        if (args.empty() || args.size() > 3) {
            return arity(name, "a Date, an optional locale and optional options");
        }
        double epoch_ms = 0.0;
        if (const DateValue* date = args[0].as_date()) {
            epoch_ms = date->epoch_ms;
        } else if (args[0].is_number()) {
            epoch_ms = args[0].number();
        } else {
            return type_error(name, "a Date or epoch milliseconds");
        }
        if (!detail::date_time_valid(epoch_ms)) {
            return fail("TESSERA_IR_EVAL_RANGE", "`Date` time value is invalid");
        }
        std::string locale(default_locale);
        if (args.size() >= 2 && !args[1].is_null()) {
            const std::string* tag = args[1].as_string();
            if (tag == nullptr) {
                return type_error(name, "a locale string");
            }
            locale = *tag;
        }
        DateTimeFormatOptions options;
        if (args.size() == 3 && !args[2].is_null()) {
            if (!is_object_like(args[2])) {
                return type_error(name, "an options object");
            }
            const std::string* date_style = nullptr;
            if (const Value* found = option_member(args[2], "dateStyle");
                found != nullptr && !found->is_null()) {
                date_style = found->as_string();
                if (date_style == nullptr) {
                    return type_error(name, "a string dateStyle option");
                }
            }
            const std::string* time_style = nullptr;
            if (const Value* found = option_member(args[2], "timeStyle");
                found != nullptr && !found->is_null()) {
                time_style = found->as_string();
                if (time_style == nullptr) {
                    return type_error(name, "a string timeStyle option");
                }
            }
            const auto parse_style = [&](const std::string& text, bool& ok) {
                ok = true;
                if (text == "short") {
                    return DateTimeFormatOptions::Style::Short;
                }
                if (text == "medium") {
                    return DateTimeFormatOptions::Style::Medium;
                }
                if (text == "long") {
                    return DateTimeFormatOptions::Style::Long;
                }
                if (text == "full") {
                    return DateTimeFormatOptions::Style::Full;
                }
                ok = false;
                return DateTimeFormatOptions::Style::Medium;
            };
            if (date_style != nullptr) {
                bool ok = true;
                options.style = parse_style(*date_style, ok);
                if (!ok) {
                    return fail("TESSERA_IR_EVAL_RANGE",
                                "`intlFormatDate` dateStyle must be short, medium, long or full");
                }
            }
            if (time_style != nullptr) {
                bool ok = true;
                options.time_style = parse_style(*time_style, ok);
                if (!ok) {
                    return fail("TESSERA_IR_EVAL_RANGE",
                                "`intlFormatDate` timeStyle must be short, medium, long or full");
                }
                options.time = true;
            }
            if (const Value* time = option_member(args[2], "time");
                time != nullptr && !time->is_null()) {
                if (time->as_bool() == nullptr) {
                    return type_error(name, "a bool time option");
                }
                options.time = *time->as_bool();
            }
            if (const Value* zone = option_member(args[2], "timeZone");
                zone != nullptr && !zone->is_null()) {
                const std::string* text = zone->as_string();
                if (text == nullptr) {
                    return type_error(name, "a string timeZone option");
                }
                if (*text != "UTC" && *text != "Etc/UTC") {
                    return fail("TESSERA_IR_EVAL_UNSUPPORTED",
                                "`intlFormatDate` supports timeZone UTC only");
                }
            }
        }
        if (callbacks.format_date_time != nullptr) {
            if (std::optional<std::string> formatted = callbacks.format_date_time(
                    callbacks.context, epoch_ms / 1000.0, locale, options);
                formatted.has_value()) {
                return Value::of_string(std::move(*formatted));
            }
        }
        return Value::of_string(fallback_date(epoch_ms, options));
    }
    return std::nullopt;
}

} // namespace tessera::compiler::eval::detail
