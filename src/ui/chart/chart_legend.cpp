// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_legend.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace tessera::ui::chart {

void ChartLegendState::resize(std::size_t series_count) {
    hidden_.resize(series_count, false);
    if (highlighted_ && *highlighted_ >= series_count) {
        highlighted_.reset();
    }
}

std::size_t ChartLegendState::visible_count() const noexcept {
    return static_cast<std::size_t>(std::ranges::count(hidden_, false));
}

bool ChartLegendState::set_hidden(std::size_t series, bool hide) {
    if (series >= hidden_.size() || hidden_[series] == hide) {
        return false;
    }
    if (hide && visible_count() <= 1) {
        return false;
    }
    hidden_[series] = hide;
    return true;
}

bool ChartLegendState::toggle(std::size_t series) {
    return series < hidden_.size() && set_hidden(series, !hidden_[series]);
}

bool ChartLegendState::show_all() {
    const bool any = visible_count() != hidden_.size();
    std::ranges::fill(hidden_, false);
    return any;
}

bool ChartLegendState::highlight(std::size_t series) {
    if (series >= hidden_.size() || highlighted_ == series) {
        return false;
    }
    highlighted_ = series;
    return true;
}

bool ChartLegendState::clear_highlight() {
    const bool had = highlighted_.has_value();
    highlighted_.reset();
    return had;
}

namespace {

rendering::path::Rgba8 palette_color(const OptionsChartPalette& pal, std::size_t series) {
    return pal.series.empty() ? rendering::path::Rgba8{0, 0, 0, 255}
                              : pal.series[series % pal.series.size()];
}

} // namespace

std::vector<ChartLegendItem> legend_items(const ChartSpec& spec, const ChartLegendState& state) {
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    std::vector<ChartLegendItem> items;
    items.reserve(spec.series.size());
    for (std::size_t i = 0; i < spec.series.size(); ++i) {
        ChartLegendItem item;
        item.series = i;
        item.name =
            spec.series[i].name.empty() ? std::format("Series {}", i + 1) : spec.series[i].name;
        item.color = palette_color(pal, i);
        item.hidden = state.hidden(i);
        item.highlighted = state.highlighted() == i;
        items.push_back(std::move(item));
    }
    return items;
}

ChartSpec apply_legend(const ChartSpec& spec, const ChartLegendState& state, float dim,
                       std::vector<std::size_t>* kept) {
    ChartSpec out = spec;
    out.series.clear();
    out.options.legend.entries.clear();
    for (const ChartLegendItem& item : legend_items(spec, state)) {
        out.options.legend.entries.push_back({item.name, item.color, item.hidden});
    }
    const auto highlighted = state.highlighted();
    const bool hides = state.visible_count() != state.size() && state.size() == spec.series.size();
    if (kept != nullptr) {
        kept->clear();
    }
    if (!hides && !highlighted) {
        out.series = spec.series;
        if (kept != nullptr) {
            for (std::size_t i = 0; i < spec.series.size(); ++i) {
                kept->push_back(i);
            }
        }
        return out;
    }
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    const float k = std::isfinite(dim) ? std::clamp(dim, 0.0f, 1.0f) : 0.35f;
    out.options.colors.clear();
    for (std::size_t i = 0; i < spec.series.size(); ++i) {
        if (state.hidden(i)) {
            continue;
        }
        out.series.push_back(spec.series[i]);
        if (hides) {
            out.series.back().key = i;
        }
        rendering::path::Rgba8 c = palette_color(pal, i);
        if (highlighted && *highlighted != i) {
            c.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(c.a) * k));
        }
        out.options.colors.push_back(c);
        if (kept != nullptr) {
            kept->push_back(i);
        }
    }
    return out;
}

} // namespace tessera::ui::chart
