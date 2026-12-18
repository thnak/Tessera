// SPDX-License-Identifier: MIT
//
// Public number/date formatting over the compiled CLDR-subset tables (issue #1613). The wrapper
// maps the public option structs onto the MessageFormat engine's internal styles, so the two
// formatting paths cannot drift.

#include "message_format_locale.hpp"
#include "tessera/appfw/i18n_format.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace tessera::appfw {
namespace {

message_format_detail::NumberStyle make_number_style(const NumberFormat& format) {
    using namespace message_format_detail;
    NumberStyle style;
    switch (format.kind) {
    case NumberFormatKind::Decimal:
        break;
    case NumberFormatKind::Percent:
        (void)parse_number_style("percent", style);
        break;
    case NumberFormatKind::Currency: {
        if (format.currency.size() == 3) {
            const std::string skeleton = "::currency/" + std::string(format.currency);
            NumberStyle parsed;
            if (parse_number_style(skeleton, parsed)) {
                style = std::move(parsed);
            }
        }
        // A malformed currency code leaves `style` at Decimal: never a half-written currency.
        break;
    }
    }
    constexpr std::uint8_t kMaxFractionDigits = 9;
    const std::uint8_t default_min = style.min_fraction;
    const std::uint8_t default_max = style.max_fraction;
    const std::uint8_t maximum = std::min<std::uint8_t>(
        format.max_fraction_digits.value_or(default_max), kMaxFractionDigits);
    const std::uint8_t minimum =
        std::min<std::uint8_t>(format.min_fraction_digits.value_or(default_min), maximum);
    style.min_fraction = minimum;
    style.max_fraction = maximum;
    style.grouping = format.grouping;
    return style;
}

message_format_detail::DateTimeStyle make_datetime_style(const DateTimeFormat& format) {
    using namespace message_format_detail;
    DateTimeStyle style;
    style.time = format.time;
    switch (format.style) {
    case DateFormatStyle::Short:
        style.length = DateLength::Short;
        break;
    case DateFormatStyle::Medium:
        style.length = DateLength::Medium;
        break;
    case DateFormatStyle::Long:
        style.length = DateLength::Long;
        break;
    case DateFormatStyle::Full:
        style.length = DateLength::Full;
        break;
    }
    return style;
}

} // namespace

std::string format_number(double value, std::string_view locale, NumberFormat format) {
    return message_format_detail::format_number(make_number_style(format), locale, value);
}

std::expected<std::string, FormatError>
format_date_time(double unix_seconds, std::string_view locale, DateTimeFormat format) {
    std::string out;
    if (!message_format_detail::format_date_time(make_datetime_style(format), locale, unix_seconds,
                                                 out)) {
        return std::unexpected(FormatError{FormatErrorCode::OutOfRange});
    }
    return out;
}

} // namespace tessera::appfw
