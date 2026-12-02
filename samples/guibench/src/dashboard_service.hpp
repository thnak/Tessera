// SPDX-License-Identifier: MIT
//
// The service of the guibench app (ui/services.json, `tessera.sample.guibench`). It owns the whole
// state of the reference app: the active nav item, the chart segment, the compare toggle, the
// status filters, the search text, the sort, the live switch with its tick counter and the export
// menu. The TSX reads the observables below and calls the manifest methods; it holds no state of
// its own.
//
// Plain C++ over appfw observables: no window, no clock. The live timer is the host's: the service
// only says whether live is on (`set_on_live`) and counts the ticks the host delivers (`tick`), so
// a TestApp-style test is deterministic.
#pragma once

#include "guibench_types.hpp"
#include "model.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace guibench {

using NavItem = gen::NavItem;
using KpiItem = gen::KpiItem;
using SparkBar = gen::SparkBar;
using ChartBar = gen::ChartBar;
using Segment = gen::Segment;
using StatusItem = gen::StatusItem;
using OrderRow = gen::OrderRow;
using MessageItem = gen::MessageItem;
using Info = gen::Info;

class DashboardService {
  public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("tessera.sample.guibench");

    // `rows` is the number of orders of the table and of messages of the feed (--rows).
    DashboardService(tessera::ui::UpdateScheduler& scheduler, std::size_t rows);
    DashboardService(const DashboardService&) = delete;
    DashboardService& operator=(const DashboardService&) = delete;

    // --- the manifest surface: what TSX may call ------------------------------------------------
    void select_nav(int index);
    void set_segment(int index);
    void toggle_compare();
    void toggle_status(int index);
    void reset();
    void apply(); // does nothing, as in the reference
    void sort_amount();
    void toggle_live();
    void toggle_menu();
    void close_menu();

    // --- native handlers and the host side ------------------------------------------------------
    void search(const std::string& text);
    // One live tick (every 100 ms while live is on): every metric card shows kpi_value(k, tick).
    void tick();
    // Called with the new state whenever the live switch flips; the host starts or stops its timer.
    void set_on_live(std::function<void(bool)> on_live) { on_live_ = std::move(on_live); }
    [[nodiscard]] bool live() const noexcept { return live_; }
    [[nodiscard]] std::uint64_t ticks() const noexcept { return tick_; }
    [[nodiscard]] std::size_t rows() const noexcept { return rows_count_; }

    // The manifest observables.
    [[nodiscard]] tessera::appfw::Observable<std::vector<NavItem>>& nav() noexcept { return nav_; }
    [[nodiscard]] tessera::appfw::Observable<KpiItem>& kpi0() noexcept { return kpi_[0]; }
    [[nodiscard]] tessera::appfw::Observable<KpiItem>& kpi1() noexcept { return kpi_[1]; }
    [[nodiscard]] tessera::appfw::Observable<KpiItem>& kpi2() noexcept { return kpi_[2]; }
    [[nodiscard]] tessera::appfw::Observable<KpiItem>& kpi3() noexcept { return kpi_[3]; }
    [[nodiscard]] tessera::appfw::Observable<std::vector<SparkBar>>& spark0() noexcept {
        return spark_[0];
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<SparkBar>>& spark1() noexcept {
        return spark_[1];
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<SparkBar>>& spark2() noexcept {
        return spark_[2];
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<SparkBar>>& spark3() noexcept {
        return spark_[3];
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<ChartBar>>& bars() noexcept {
        return bars_;
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<Segment>>& segments() noexcept {
        return segments_;
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<StatusItem>>& statuses() noexcept {
        return statuses_;
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<OrderRow>>& orders() noexcept {
        return orders_;
    }
    [[nodiscard]] tessera::appfw::Observable<std::vector<MessageItem>>& messages() noexcept {
        return messages_;
    }
    [[nodiscard]] tessera::appfw::Observable<Info>& info() noexcept { return info_; }

  private:
    void publish_nav();
    void publish_kpis();
    void publish_chart();
    void publish_filters();
    void publish_orders();
    void publish_info();

    std::size_t rows_count_;
    std::size_t active_nav_ = 0;
    std::size_t segment_ = 0;
    bool compare_ = false;
    bool sorted_ = false;
    bool live_ = false;
    bool menu_ = false;
    std::uint64_t tick_ = 0;
    std::array<bool, 4> shown_{true, true, true, true};
    std::string search_;
    std::function<void(bool)> on_live_;

    tessera::appfw::Observable<std::vector<NavItem>> nav_;
    std::array<tessera::appfw::Observable<KpiItem>, kKpiCount> kpi_;
    std::array<tessera::appfw::Observable<std::vector<SparkBar>>, kKpiCount> spark_;
    tessera::appfw::Observable<std::vector<ChartBar>> bars_;
    tessera::appfw::Observable<std::vector<Segment>> segments_;
    tessera::appfw::Observable<std::vector<StatusItem>> statuses_;
    tessera::appfw::Observable<std::vector<OrderRow>> orders_;
    tessera::appfw::Observable<std::vector<MessageItem>> messages_;
    tessera::appfw::Observable<Info> info_;
};

} // namespace guibench
