// SPDX-License-Identifier: MIT
//
// Text options of the options record (docs/design/chart-text.md): number and label formats, axis
// labels and titles, the chart title and subtitle, legend placement and data labels. Plain data
// like the rest of ChartOptions: no pointers except the datetime formatter hook, which is a C++
// seam the time model fills and which a lowered IR record never sets.

#pragma once

#include <cstdint>
#include <string>

namespace tessera::ui::chart {

// How a number becomes a label. Locale-free and deterministic: the separators are data, never read
// from the host, and the digits come from the C++ formatter's fixed notation.
//   decimals   -1 picks the digits itself (enough to show the tick step on an axis, at most 2 for a
//              data label, 1 when compact) and trims trailing zeros; 0..10 prints exactly that many
//              digits and keeps the zeros.
//   thousands  group the integer digits in threes with thousands_separator.
//   compact    1200 is "1.2K", 3400000 is "3.4M" (K, M, B, T).
struct ChartNumberFormat {
    int decimals = -1;
    bool thousands = false;
    bool compact = false;
    std::string prefix;
    std::string suffix;
    std::string thousands_separator = ",";
    std::string decimal_separator = ".";
};

// A custom formatter for a value: the seam the datetime axis (docs/design/chart-time-model.md)
// fills with a date formatter. When set it replaces `number`. `user` is passed back unchanged and
// must outlive the spec. Not part of the lowered record.
using ChartLabelHook = std::string (*)(double value, const void* user);

struct ChartLabelFormat {
    ChartNumberFormat number;
    ChartLabelHook hook = nullptr;
    const void* hook_user = nullptr;
};

// Tick labels of one axis. The axes are positional: xaxis is the bottom axis and yaxis the left
// axis, also for a horizontal bar chart (there the bottom axis holds the values and the left axis
// the categories, which come from xaxis.categories).
//   rotate           degrees, -90..90, clockwise positive; bottom axis only. 0 is horizontal.
//   trim             shorten a label that is wider than its band with an ellipsis.
//   max_length       characters kept before the ellipsis, 0 keeps all.
//   hide_overlapping drop labels (keeping the first) until the rest do not touch.
struct ChartAxisLabelOptions {
    bool show = true;
    ChartLabelFormat format;
    float font_size = 11.0f;
    float rotate = 0.0f;
    bool trim = false;
    int max_length = 0;
    bool hide_overlapping = true;
};

struct ChartAxisTitleOptions {
    std::string text; // empty draws nothing
    float font_size = 12.0f;
};

enum class ChartTextAlign : std::uint8_t { Left, Center, Right };

struct ChartTitleOptions {
    std::string text; // empty draws nothing
    ChartTextAlign align = ChartTextAlign::Left;
    float font_size = 16.0f;
};

enum class ChartLegendPosition : std::uint8_t { Top, Bottom, Left, Right };

// Where a data label sits on a bar. Auto is Center in a stack and End otherwise. End is just
// outside the value end of the bar, Center the middle, Base inside at the baseline edge.
enum class ChartDataLabelPosition : std::uint8_t { Auto, End, Center, Base };

} // namespace tessera::ui::chart
