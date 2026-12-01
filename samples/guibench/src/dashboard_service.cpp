// SPDX-License-Identifier: MIT

#include "dashboard_service.hpp"

#include <algorithm>
#include <utility>

namespace guibench {
namespace {

std::string avatar_class(std::size_t index) { return "av" + std::to_string(index); }

const char* status_tone(Status status) {
    switch (status) {
    case Status::Paid:
        return "st-paid";
    case Status::Refunded:
        return "st-refunded";
    case Status::Shipped:
        return "st-shipped";
    case Status::Pending:
        return "st-pending";
    }
    return "";
}

} // namespace

DashboardService::DashboardService(tessera::ui::UpdateScheduler& scheduler, std::size_t rows)
    : rows_count_(rows), nav_(scheduler, {}),
      kpi_{{{scheduler, {}}, {scheduler, {}}, {scheduler, {}}, {scheduler, {}}}},
      spark_{{{scheduler, {}}, {scheduler, {}}, {scheduler, {}}, {scheduler, {}}}},
      bars_(scheduler, {}), segments_(scheduler, {}), statuses_(scheduler, {}),
      orders_(scheduler, {}), messages_(scheduler, {}), info_(scheduler, {}) {
    for (std::size_t k = 0; k < kKpiCount; ++k) {
        std::vector<SparkBar> spark;
        for (std::size_t i = 0; i < kSparkBars; ++i) {
            spark.push_back(SparkBar{static_cast<int>(i), kKpis[k].spark[i]});
        }
        spark_[k].set(std::move(spark));
    }
    std::vector<MessageItem> feed;
    for (std::size_t i = 0; i < rows_count_; ++i) {
        const Message m = message(i);
        feed.push_back(MessageItem{static_cast<int>(i), m.author, m.initials,
                                   avatar_class(m.avatar), m.time, m.body});
    }
    messages_.set(std::move(feed));
    publish_nav();
    publish_kpis();
    publish_chart();
    publish_filters();
    publish_orders();
    publish_info();
}

void DashboardService::publish_nav() {
    std::vector<NavItem> items;
    for (std::size_t i = 0; i < kNavCount; ++i) {
        items.push_back(NavItem{static_cast<int>(i), kNavItems[i], i == active_nav_,
                                i == kBadgeItem ? kBadgeCount : 0});
    }
    nav_.set(std::move(items));
}

void DashboardService::publish_kpis() {
    for (std::size_t k = 0; k < kKpiCount; ++k) {
        kpi_[k].set(KpiItem{static_cast<int>(k), kKpis[k].label, kpi_value(k, tick_),
                            kKpis[k].delta, kKpis[k].up ? "up" : "down"});
    }
}

void DashboardService::publish_chart() {
    std::vector<ChartBar> bars;
    for (std::size_t i = 0; i < kChartBars; ++i) {
        bars.push_back(
            ChartBar{static_cast<int>(i), bar_height(segment_, i), previous_height(segment_, i)});
    }
    bars_.set(std::move(bars));
    std::vector<Segment> segments;
    for (std::size_t i = 0; i < kSegmentCount; ++i) {
        segments.push_back(Segment{static_cast<int>(i), kSegments[i], i == segment_});
    }
    segments_.set(std::move(segments));
}

void DashboardService::publish_filters() {
    std::vector<StatusItem> items;
    for (std::size_t k = 0; k < kStatusOrder.size(); ++k) {
        items.push_back(StatusItem{static_cast<int>(k), status_label(kStatusOrder[k]), shown_[k]});
    }
    statuses_.set(std::move(items));
}

void DashboardService::publish_orders() {
    std::vector<std::size_t> indices;
    std::vector<Order> data;
    for (std::size_t i = 0; i < rows_count_; ++i) {
        Order o = order(i);
        if (visible(o, shown_, search_)) {
            indices.push_back(i);
            data.push_back(std::move(o));
        }
    }
    std::vector<std::size_t> sequence(data.size());
    for (std::size_t i = 0; i < sequence.size(); ++i) {
        sequence[i] = i;
    }
    if (sorted_) {
        // Largest amount first; equal amounts keep the order of the data.
        std::stable_sort(sequence.begin(), sequence.end(), [&](std::size_t a, std::size_t b) {
            return data[a].cents > data[b].cents;
        });
    }
    std::vector<OrderRow> rows;
    rows.reserve(sequence.size());
    for (const std::size_t s : sequence) {
        const Order& o = data[s];
        rows.push_back(OrderRow{static_cast<int>(indices[s]), "#" + std::to_string(o.number),
                                o.customer, o.initials, avatar_class(o.avatar),
                                status_tone(o.status), status_label(o.status),
                                static_cast<float>(o.progress) * 1.2F, amount_text(o)});
    }
    orders_.set(std::move(rows));
}

void DashboardService::publish_info() {
    Info info;
    info.page = active_nav_ == 0 ? 0 : active_nav_ == kBadgeItem ? 1 : 2;
    info.title = "Overview"; // the reference's PAGE_TITLE stays on every page
    info.search = search_;
    info.compare = compare_;
    info.live = live_;
    info.menu = menu_;
    info.sorted = sorted_;
    info.shown = static_cast<int>(orders_.get().size());
    info_.set(std::move(info));
}

void DashboardService::select_nav(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= kNavCount) {
        return;
    }
    active_nav_ = static_cast<std::size_t>(index);
    menu_ = false;
    publish_nav();
    publish_info();
}

void DashboardService::set_segment(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= kSegmentCount) {
        return;
    }
    segment_ = static_cast<std::size_t>(index);
    publish_chart();
}

void DashboardService::toggle_compare() {
    compare_ = !compare_;
    publish_info();
}

void DashboardService::toggle_status(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= shown_.size()) {
        return;
    }
    shown_[static_cast<std::size_t>(index)] = !shown_[static_cast<std::size_t>(index)];
    publish_filters();
    publish_orders();
    publish_info();
}

void DashboardService::reset() {
    shown_ = {true, true, true, true};
    compare_ = false;
    segment_ = 0;
    search_.clear();
    publish_filters();
    publish_chart();
    publish_orders();
    publish_info();
}

void DashboardService::apply() {}

void DashboardService::sort_amount() {
    sorted_ = !sorted_;
    publish_orders();
    publish_info();
}

void DashboardService::toggle_live() {
    live_ = !live_;
    if (!live_) {
        tick_ = 0;
        publish_kpis();
    }
    if (on_live_) {
        on_live_(live_);
    }
    publish_info();
}

void DashboardService::toggle_menu() {
    menu_ = !menu_;
    publish_info();
}

void DashboardService::close_menu() {
    menu_ = false;
    publish_info();
}

void DashboardService::search(const std::string& text) {
    if (text == search_) {
        return;
    }
    search_ = text;
    publish_orders();
    publish_info();
}

void DashboardService::tick() {
    if (!live_) {
        return;
    }
    ++tick_;
    publish_kpis();
}

} // namespace guibench
