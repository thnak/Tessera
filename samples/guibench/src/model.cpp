// SPDX-License-Identifier: MIT

#include "model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace guibench {
namespace {

constexpr std::array<const char*, 16> kFirstNames = {"Olivia", "Liam",   "Emma",  "Noah",
                                                     "Ava",    "Elias",  "Mia",   "Lucas",
                                                     "Sofia",  "Mateo",  "Clara", "Jonas",
                                                     "Lea",    "Felix",  "Hanna", "Theo"};
constexpr std::array<const char*, 13> kLastNames = {
    "Schmidt", "Garcia", "Nguyen", "Okafor", "Rossi",  "Kowalski", "Silva",
    "Tanaka",  "Dubois", "Moreau", "Larsen", "Novak",  "Petrov"};
constexpr std::size_t kAvatarColors = 8;

constexpr std::array<const char*, 12> kSentences = {
    "The export for last quarter is ready and I attached the summary to the ticket.",
    "Could you take another look at the numbers for the northern region before the call?",
    "We shipped the fix this morning.",
    "Refunds are up a little this week, mostly from one campaign that ran with the wrong price.",
    "Thanks, that works for me.",
    "I moved the review to Thursday so that everyone from the warehouse team can join us.",
    "The new dashboard loads much faster on the old laptops, which the support team noticed at once.",
    "Please confirm the address.",
    "Two orders are still waiting for the customs papers and should go out early next week.",
    "Let me know if anything is missing.",
    "Conversion went down after the redesign of the checkout, so we are testing the old layout again.",
    "Great work on the launch!",
};

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string two_digits(std::uint64_t value) {
    char text[16];
    std::snprintf(text, sizeof text, "%02llu", static_cast<unsigned long long>(value));
    return text;
}

} // namespace

const std::array<const char*, kNavCount> kNavItems = {"Overview", "Orders",    "Customers",
                                                      "Products", "Analytics", "Reports",
                                                      "Messages", "Settings",  "Help"};
const std::array<const char*, kSegmentCount> kSegments = {"Day", "Week", "Month"};

const std::array<Kpi, kKpiCount> kKpis = {{
    {"Total revenue", "$84,254", "+12.4%", true,
     {14, 18, 16, 22, 20, 26, 24, 30, 28, 34, 38, 44}},
    {"Active users", "2,431", "+4.1%", true, {20, 22, 18, 24, 26, 22, 28, 30, 26, 32, 30, 34}},
    {"Conversion", "3.28%", "-0.6%", false, {36, 34, 38, 30, 32, 28, 30, 24, 26, 22, 20, 18}},
    {"Avg. order", "$94.12", "+1.9%", true, {24, 26, 22, 28, 24, 30, 28, 26, 32, 30, 34, 32}},
}};

std::string thousands(std::uint64_t value) {
    std::string text = std::to_string(value);
    std::size_t at = text.size();
    while (at > 3) {
        at -= 3;
        text.insert(at, ",");
    }
    return text;
}

std::string kpi_value(std::size_t k, std::uint64_t tick) {
    if (tick == 0) {
        return kKpis[k].value;
    }
    const std::uint64_t step = (tick * 37 + k * 11) % 97;
    switch (k) {
    case 0:
        return "$" + thousands(84000 + step * 13);
    case 1:
        return thousands(2400 + step);
    case 2:
        return "3." + two_digits(step) + "%";
    default:
        return "$" + std::to_string(90 + step % 9) + "." + two_digits(step);
    }
}

float bar_height(std::size_t series, std::size_t i) {
    constexpr std::array<int, 12> wave = {0, 22, 48, 70, 88, 96, 90, 74, 52, 30, 12, 4};
    const float base = static_cast<float>(wave[(i + series * 3) % wave.size()]);
    const float jitter = static_cast<float>((i * 37 + series * 53) % 41);
    return 40.0F + base + jitter + 20.0F * static_cast<float>(series);
}

float previous_height(std::size_t series, std::size_t i) {
    return std::round(bar_height(series, (i + 5) % kChartBars) * 0.8F);
}

const char* status_label(Status status) {
    switch (status) {
    case Status::Paid:
        return "Paid";
    case Status::Refunded:
        return "Refunded";
    case Status::Shipped:
        return "Shipped";
    case Status::Pending:
        return "Pending";
    }
    return "";
}

std::size_t filter_row(Status status) {
    const auto it = std::find(kStatusOrder.begin(), kStatusOrder.end(), status);
    return it == kStatusOrder.end() ? 0 : static_cast<std::size_t>(it - kStatusOrder.begin());
}

std::uint64_t cents(std::size_t i) {
    return ((static_cast<std::uint64_t>(i) * 7919) % 500000) + 1000;
}

Order order(std::size_t i) {
    const std::string first = kFirstNames[(i * 7) % kFirstNames.size()];
    const std::string last = kLastNames[(i * 5 + i / 3) % kLastNames.size()];
    constexpr std::array<Status, 4> statuses = {Status::Paid, Status::Refunded, Status::Shipped,
                                                Status::Pending};
    return Order{static_cast<std::uint32_t>(10200 + i),
                 first + " " + last,
                 first.substr(0, 1) + last.substr(0, 1),
                 (i * 5) % kAvatarColors,
                 statuses[i % 4],
                 static_cast<std::uint32_t>((i * 37) % 101),
                 cents(i)};
}

std::string amount_text(const Order& order) {
    return "$" + thousands(order.cents / 100) + "." + two_digits(order.cents % 100);
}

bool visible(const Order& order, const std::array<bool, 4>& shown, const std::string& search) {
    return shown[filter_row(order.status)] &&
           (search.empty() || lower(order.customer).find(lower(search)) != std::string::npos);
}

Message message(std::size_t i) {
    const std::string first = kFirstNames[(i * 3 + 1) % kFirstNames.size()];
    const std::string last = kLastNames[(i * 7 + 2) % kLastNames.size()];
    std::string body;
    for (std::size_t k = 0; k <= i % 3; ++k) {
        if (k > 0) {
            body += " ";
        }
        body += kSentences[(i * 5 + k * 7) % kSentences.size()];
    }
    return Message{first + " " + last,
                   first.substr(0, 1) + last.substr(0, 1),
                   (i * 3) % kAvatarColors,
                   two_digits(8 + (i / 6) % 10) + ":" + two_digits((i * 7) % 60),
                   body};
}

} // namespace guibench
