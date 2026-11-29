// SPDX-License-Identifier: MIT
//
// Compact number notation (`::compact-short`, `::compact-long`) from a CLDR-subset scale table
// (docs/design/message-format.md section 8). Long names exist for en only; other languages fall
// back to their short forms.

#include "message_format_locale.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::appfw::message_format_detail {
namespace {

constexpr std::size_t kScales = 4; // thousand, million, billion, trillion

struct CompactData {
    std::string_view language; // empty: CLDR root
    std::array<std::string_view, kScales> short_suffix;
    std::array<std::string_view, kScales> long_suffix; // empty array entries: use the short form
};

// An empty short suffix means the language does not abbreviate that scale (de thousand).
constexpr CompactData kCompact[] = {
    {"en", {"K", "M", "B", "T"}, {" thousand", " million", " billion", " trillion"}},
    {"fr", {"\u00a0k", "\u00a0M", "\u00a0Md", "\u00a0Bn"}, {}},
    {"es", {"\u00a0mil", "\u00a0M", "\u00a0mil\u00a0M", "\u00a0B"}, {}},
    {"de", {"", "\u00a0Mio.", "\u00a0Mrd.", "\u00a0Bio."}, {}},
    {"", {"K", "M", "G", "T"}, {}},
};

const CompactData& data_for(std::string_view language) {
    for (const CompactData& data : kCompact) {
        if (data.language == language) {
            return data;
        }
    }
    return kCompact[std::size(kCompact) - 1];
}

// Fixed digits of |value| with trailing fraction zeros trimmed.
void digits_of(double value, int decimals, std::string& integer, std::string& fraction) {
    std::array<char, 400> buffer{};
    const auto [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                         std::chars_format::fixed, decimals);
    const std::string_view text = ec == std::errc{}
                                      ? std::string_view(buffer.data(), end - buffer.data())
                                      : std::string_view("0");
    const std::size_t dot = text.find('.');
    integer = std::string(text.substr(0, dot));
    fraction = dot == std::string_view::npos ? std::string() : std::string(text.substr(dot + 1));
    while (!fraction.empty() && fraction.back() == '0') {
        fraction.pop_back();
    }
}

int decimals_for(double scaled) {
    if (scaled >= 10.0 || scaled <= 0.0) {
        return 0;
    }
    if (scaled >= 1.0) {
        return 1;
    }
    return std::min(9, 1 - static_cast<int>(std::floor(std::log10(scaled))));
}

} // namespace

CompactDigits compact_digits(double magnitude, bool long_form, std::string_view language) {
    const CompactData& data = data_for(language);
    std::size_t scale = 0;
    if (magnitude >= 1000.0) {
        scale = std::min<std::size_t>(kScales, static_cast<std::size_t>(std::log10(magnitude) / 3));
    }
    CompactDigits out;
    for (;;) {
        const double scaled = magnitude / std::pow(10.0, 3.0 * static_cast<double>(scale));
        const bool abbreviated = scale > 0 && !data.short_suffix[scale - 1].empty();
        digits_of(scaled, abbreviated || scale == 0 ? decimals_for(scaled) : 0, out.integer,
                  out.fraction);
        // Rounding can carry into the next scale (999999 is 1M, not 1000K).
        const bool carries =
            out.integer.size() > 3 && scale < kScales && (scale == 0 || abbreviated);
        const bool de_integer_carry =
            scale > 0 && !abbreviated && out.integer.size() > 6 && scale < kScales;
        if (carries || de_integer_carry) {
            ++scale;
            continue;
        }
        if (!abbreviated && scale > 0) {
            // Unabbreviated thousands print as plain integers; the loop above already counted the
            // value in thousands, so redo it unscaled.
            digits_of(magnitude, 0, out.integer, out.fraction);
            if (out.integer.size() > 6 && scale < kScales) {
                ++scale;
                continue;
            }
            out.suffix = {};
            return out;
        }
        out.suffix = {};
        if (scale > 0) {
            const bool use_long = long_form && !data.long_suffix[scale - 1].empty();
            out.suffix = use_long ? data.long_suffix[scale - 1] : data.short_suffix[scale - 1];
        }
        return out;
    }
}

} // namespace tessera::appfw::message_format_detail
