// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::runtime {
class Clock;
}

namespace tessera::compiler::eval {

// ADR-140 section 3.3 (#1798): the host seams the interpreter standard library reads. It never
// reads the wall clock, the OS locale or unseeded randomness: the host supplies a `Clock`, the
// active locale tag and formatting callbacks (normally the app locale service's
// `format_number`/`format_date_time`), and either a fixed seed or a deterministic source.
struct NumberFormatOptions {
    enum class Kind : std::uint8_t { Decimal, Percent, Currency };
    Kind kind = Kind::Decimal;
    std::string currency; // ISO 4217 code for Currency
    std::optional<int> min_fraction_digits;
    std::optional<int> max_fraction_digits;
    bool grouping = true;
};

struct DateTimeFormatOptions {
    enum class Style : std::uint8_t { Short, Medium, Long, Full };
    Style style = Style::Medium;
    bool time = false;
    Style time_style = Style::Short;
};

// Locale formatting callbacks. `context` is opaque to the evaluator. With no callback installed a
// deterministic locale-independent fallback is used (documented in ir-v1-expr.md section 4.7), so
// an evaluation is still reproducible without an app locale service.
struct LocaleCallbacks {
    void* context = nullptr;
    std::string (*format_number)(void* context, double value, std::string_view locale,
                                 const NumberFormatOptions& options) = nullptr;
    std::optional<std::string> (*format_date_time)(void* context, double unix_seconds,
                                                   std::string_view locale,
                                                   const DateTimeFormatOptions& options) = nullptr;
};

// A host-provided seeded source for `Math.random()`: returns a value in [0, 1). A source outside
// that range is refused as a type error so a broken host cannot violate the contract.
using RandomSourceFn = double (*)(void* context);

} // namespace tessera::compiler::eval
