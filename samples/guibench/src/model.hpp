// SPDX-License-Identifier: MIT
//
// The data of the gui-bench "app" scenario (https://github.com/zortax/gui-bench, the Overview and
// Messages pages), ported one to one from the reference spec so every framework shows the same
// numbers: the nine nav items, the four metric cards, the chart series, the orders, the messages
// and the live values. Pure C++ with no UI types, so the functions are testable and deterministic.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace guibench {

inline constexpr std::size_t kNavCount = 9;
inline constexpr std::size_t kBadgeItem = 6; // the Messages item, which carries the badge
inline constexpr int kBadgeCount = 3;
inline constexpr std::size_t kKpiCount = 4;
inline constexpr std::size_t kSparkBars = 12;
inline constexpr std::size_t kChartBars = 24;
inline constexpr std::size_t kSegmentCount = 3;

extern const std::array<const char*, kNavCount> kNavItems;
extern const std::array<const char*, kSegmentCount> kSegments;

struct Kpi {
    const char* label;
    const char* value;
    const char* delta;
    bool up;
    std::array<float, kSparkBars> spark;
};
extern const std::array<Kpi, kKpiCount> kKpis;

// The value text of metric card k at live tick `tick` (tick 0 is the startup value).
[[nodiscard]] std::string kpi_value(std::size_t k, std::uint64_t tick);
// A number with a comma between every three digits.
[[nodiscard]] std::string thousands(std::uint64_t value);

// Heights in px of chart bar i (0..24) of series (0..3) and of its previous period.
[[nodiscard]] float bar_height(std::size_t series, std::size_t i);
[[nodiscard]] float previous_height(std::size_t series, std::size_t i);

enum class Status { Paid, Refunded, Shipped, Pending };
// The order of the filter checkboxes.
inline constexpr std::array<Status, 4> kStatusOrder = {Status::Paid, Status::Pending,
                                                       Status::Shipped, Status::Refunded};
[[nodiscard]] const char* status_label(Status status);
// The index of a status in kStatusOrder, which is its checkbox row.
[[nodiscard]] std::size_t filter_row(Status status);

struct Order {
    std::uint32_t number;
    std::string customer;
    std::string initials;
    std::size_t avatar; // index into the eight avatar colors
    Status status;
    std::uint32_t progress; // percent
    std::uint64_t cents;
};

[[nodiscard]] Order order(std::size_t i);
[[nodiscard]] std::uint64_t cents(std::size_t i);
[[nodiscard]] std::string amount_text(const Order& order);
// True when the order passes the status filter and the case-insensitive customer search.
[[nodiscard]] bool visible(const Order& order, const std::array<bool, 4>& shown,
                           const std::string& search);

struct Message {
    std::string author;
    std::string initials;
    std::size_t avatar;
    std::string time;
    std::string body;
};
[[nodiscard]] Message message(std::size_t i);

} // namespace guibench
