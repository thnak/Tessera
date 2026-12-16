// SPDX-License-Identifier: MIT

#include "parity_builders.hpp"
#include "parity_scenarios.hpp"
#include "tessera/ui/layout/yoga_counters.hpp"

#include <algorithm>
#include <cstdint>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutInput;
using ui::layout::LayoutResult;

constexpr std::size_t kRows = 3000;

struct RowState {
    std::uint64_t key = 0;
    std::string label;
    const char* height = "24px";
};

LayoutInput row_input(const RowState& row, bool wrapped) {
    const std::uint64_t id = 1000 + row.key * 10;
    std::vector<LayoutInput> cells;
    for (std::uint64_t cell = 1; cell <= 3; ++cell) {
        const std::string content =
            cell == 3 ? row.label
                      : "row " + std::to_string(row.key) + " cell " + std::to_string(cell);
        cells.push_back(text({{"flex-grow", "1"}}, content, false, id + cell));
    }
    LayoutInput node = box({{"display", "flex"}, {"flex-direction", "row"}, {"flex-shrink", "0"}},
                           std::move(cells), id);
    node.style.set("height", row.height);
    if (!wrapped) {
        return node;
    }
    std::vector<LayoutInput> inner;
    inner.push_back(std::move(node));
    return box({{"display", "contents"}}, std::move(inner), id + 5);
}

LayoutInput list_input(const std::vector<RowState>& rows, bool wrapped) {
    std::vector<LayoutInput> children;
    children.reserve(rows.size());
    for (const RowState& row : rows) {
        children.push_back(row_input(row, wrapped));
    }
    return box({{"display", "flex"}, {"flex-direction", "column"}, {"width", "600px"}},
               std::move(children), 1);
}

std::vector<RowState> fresh_rows() {
    std::vector<RowState> rows;
    for (std::uint64_t key = 0; key < kRows; ++key) {
        rows.push_back(RowState{key, "value " + std::to_string(key), "24px"});
    }
    return rows;
}

void run_one(const DriverFactory& factory, const std::string& prefix, bool wrapped,
             Baseline& baseline, std::vector<std::string>& problems) {
    auto driver = factory.make(Measurer::Stub);
    if (!driver) {
        problems.push_back(prefix + ": " + driver.error());
        return;
    }
    const ui::layout::LayoutViewport viewport{600.0f, 800.0f};
    LayoutResult result;
    std::vector<RowState> rows = fresh_rows();
    const auto pass = [&](const char* step) {
        const VisitProbe probe;
        driver->update(result, list_input(rows, wrapped), viewport);
        baseline.record(prefix + "." + step, probe.take());
    };

    const ui::layout::YogaArenaStats before = ui::layout::yoga_arena_stats();
    ui::layout::reset_yoga_arena_peak();
    pass("first");
    const ui::layout::YogaArenaStats after = ui::layout::yoga_arena_stats();
    baseline.record_ledger(prefix + ".live_nodes", after.live_nodes - before.live_nodes);
    baseline.record_ledger(prefix + ".peak_live_nodes", after.peak_live_nodes - before.live_nodes);

    pass("steady");
    for (const std::size_t index : {7U, 1500U, 2992U}) {
        rows[index].label += " edited";
    }
    pass("edit3_text");
    for (const std::size_t index : {7U, 1500U, 2992U}) {
        rows[index].height = "30px";
    }
    pass("resize3");
    rows.insert(rows.begin() + 1000, RowState{kRows + 1, "inserted", "24px"});
    rows.insert(rows.begin() + 2000, RowState{kRows + 2, "inserted", "24px"});
    pass("insert2");
    rows.erase(rows.begin() + 500);
    rows.erase(rows.begin() + 2500);
    pass("remove2");
    std::reverse(rows.begin(), rows.end());
    pass("reverse");
}

} // namespace

void run_list_scenarios(const DriverFactory& factory, Baseline& baseline,
                        std::vector<std::string>& problems) {
    ui::layout::enable_yoga_event_counters();
    run_one(factory, "list3000", false, baseline, problems);
    run_one(factory, "list3000_contents", true, baseline, problems);
    baseline.record_ledger("yoga_node_bytes", ui::layout::yoga_arena_stats().node_bytes);
}

} // namespace tessera::layout_parity
