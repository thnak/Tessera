// SPDX-License-Identifier: MIT

#include "stream_dashboard.hpp"
#include "stream_load.hpp"
#include "tessera/ui/chart/chart_render.hpp"

#include <algorithm>
#include <utility>

namespace tessera::samples::stream {
namespace {

namespace rhi = tessera::rendering::rhi;
using namespace load;
using ui::chart::ChartNode;
using ui::chart::ChartSample;
using ui::chart::ChartSeriesStyle;

ChartNode make_chart(std::size_t index) {
    ChartNode chart(kSeriesPerChart, kCapacity, plot_for(index));
    for (std::size_t series = 0; series < kSeriesPerChart; ++series) {
        chart.set_style(series, ChartSeriesStyle{kSeriesColors[index][series], 2.0f, 0.0f});
    }
    chart.set_value_range(ui::chart::ChartValueRange{0.0f, 100.0f});
    return chart;
}

} // namespace

StreamDashboard::StreamDashboard()
    : charts_{make_chart(0), make_chart(1), make_chart(2), make_chart(3)},
      damage_(rendering::DamageConfig{{kWidth, kHeight}, 16}),
      meter_(meter_fill()) {
    for (std::size_t chart = 0; chart < kChartCount; ++chart) {
        for (std::size_t series = 0; series < kSeriesPerChart; ++series) {
            rng_[chart][series] = 0x9E3779B9U + static_cast<std::uint32_t>(chart * 16 + series);
        }
    }
}

rhi::Rect StreamDashboard::meter_fill() const noexcept {
    // The meter shows how many chart segments the last frame rebuilt, as a share of every segment
    // the four charts can hold.
    constexpr std::size_t kTotal = kChartCount * kSeriesPerChart * (kCapacity - 1);
    const std::size_t clamped = std::min(work_.segments_rebuilt, kTotal);
    const float width = static_cast<float>(clamped * 220U / kTotal);
    return {kMeterTrack.x, kMeterTrack.y, width, kMeterTrack.height};
}

void StreamDashboard::step() {
    damage_.clear();
    work_ = FrameWork{};

    for (std::size_t chart = 0; chart < kChartCount; ++chart) {
        const Schedule& schedule = kSchedule[chart];
        if (frame_ % schedule.period != 0) {
            continue;
        }
        for (std::uint32_t n = 0; n < schedule.samples; ++n) {
            const std::uint64_t index = counters_[chart]++;
            for (std::size_t series = 0; series < kSeriesPerChart; ++series) {
                const float value = load_value(schedule, series, index, rng_[chart][series]);
                if (charts_[chart].append(series, ChartSample{static_cast<double>(index), value})) {
                    ++work_.samples_appended;
                }
            }
        }
        const ui::chart::ChartDamage& damage = charts_[chart].rebuild();
        for (const rhi::Rect& rect : damage) {
            damage_.add(rect);
        }
        ++work_.charts_updated;
        work_.segments_rebuilt += charts_[chart].retained_segments();
    }

    // The meter repaints when its fill width changes (its colour is a function of the width).
    const rhi::Rect previous = meter_;
    meter_ = meter_fill();
    if (previous.width != meter_.width) {
        damage_.add(kMeterTrack);
    }

    if (frame_ == 0) {
        damage_.force_full_redraw();
    }
    work_.damage_rects = damage_.rects().size();
    work_.full_redraw = damage_.full_redraw();
    ++frame_;
}

rendering::RedrawPlan StreamDashboard::make_plan() const {
    rendering::RedrawPlan plan = rendering::make_redraw_plan(damage_);
    if (rendering::should_full_redraw(plan, damage_.target())) {
        plan.full_redraw = true;
        plan.scissors.assign(1, rhi::Scissor{0, 0, kWidth, kHeight});
    }
    return plan;
}

void StreamDashboard::paint(ui::paint::PaintSink& sink) const {
    sink.fill_rect({0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)},
                   kBackground);
    sink.fill_rect({0.0f, 0.0f, static_cast<float>(kWidth), 32.0f}, kHeader);
    sink.fill_rect(kMeterTrack, kTrack);
    // Decided from the fill width, the one thing damage tracks: a colour that could change without
    // the width changing would not be repainted by a partial redraw.
    const bool busy = meter_.width > kMeterTrack.width * 0.5f;
    if (meter_.width > 0.0f) {
        sink.fill_rect(meter_, busy ? kMeterBusy : kMeterOk);
    }
    for (std::size_t chart = 0; chart < kChartCount; ++chart) {
        sink.fill_rect(kCards[chart], kCard);
        const rhi::Rect plot = plot_for(chart);
        for (int line = 1; line < 4; ++line) {
            sink.fill_rect(
                {plot.x, plot.y + plot.height * static_cast<float>(line) * 0.25f, plot.width, 1.0f},
                kGrid);
        }
        ui::chart::paint_chart(charts_[chart], sink);
    }
}

} // namespace tessera::samples::stream
