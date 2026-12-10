// SPDX-License-Identifier: MIT
//
// What a keyed list reorder costs Yoga (the "sort 3000 rows" probe of docs/design/perf-native-gpu).
// The retained tree is laid out, the rows are reordered, and it is laid out again: the Yoga visit
// and dirty counters (perf_counters.hpp) say how many rows were laid out again and how many were
// answered from Yoga's per-node cache, instead of inferring it from a profile.

#include "layout_retained.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/yoga_counters.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::layout::detail::RetainedTree;
using tessera::ui::style::ComputedStyle;
namespace perf = tessera::ui::perf;

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

// A row like guibench's: a flex row of three text cells. Every row shares one computed style and
// the rows differ only in their text, as the keyed rows of an app do.
LayoutInput row(std::uint64_t key, const ComputedStyle& row_style, const ComputedStyle& cell_style,
                const std::string& suffix) {
    LayoutInput result;
    result.id = 1000 + key * 10;
    result.style = row_style;
    for (std::uint64_t cell = 1; cell <= 3; ++cell) {
        LayoutInput text;
        text.id = result.id + cell;
        text.style = cell_style;
        text.set_text("row " + std::to_string(key) + " cell " + std::to_string(cell) + suffix);
        result.children.push_back(std::move(text));
    }
    return result;
}

LayoutInput list(const std::vector<std::uint64_t>& order, std::uint64_t edited_from) {
    const ComputedStyle row_style =
        style({{"display", "flex"}, {"flex-direction", "row"}, {"height", "24px"}});
    const ComputedStyle cell_style = style({{"flex-grow", "1"}});
    LayoutInput root;
    root.id = 1;
    root.style = style({{"display", "flex"}, {"flex-direction", "column"}, {"width", "600px"}});
    for (const std::uint64_t key : order) {
        root.children.push_back(row(key, row_style, cell_style, key >= edited_from ? "!" : ""));
    }
    return root;
}

bool expect(bool condition, const char* message, std::uint64_t value) {
    if (!condition) {
        tessera::testing::err() << "retained cache: " << message << " (" << value << ")\n";
    }
    return condition;
}

std::uint64_t count(const perf::CounterSnapshot& moved, perf::Counter counter) {
    return moved[static_cast<std::size_t>(counter)];
}

void print(const char* label, const perf::CounterSnapshot& moved) {
    tessera::testing::out() << "retained cache: " << label
                            << " laid=" << count(moved, perf::Counter::LayoutYogaLaid)
                            << " measured=" << count(moved, perf::Counter::LayoutYogaMeasured)
                            << " cached_layout="
                            << count(moved, perf::Counter::LayoutYogaCachedLayout)
                            << " cached_measure="
                            << count(moved, perf::Counter::LayoutYogaCachedMeasure)
                            << " dirtied=" << count(moved, perf::Counter::LayoutNodesDirtied)
                            << "\n";
}

struct Probe {
    perf::CounterSnapshot steady;
    perf::CounterSnapshot reordered;
    perf::CounterSnapshot edited;
};

// Lays `rows` keyed rows out, then lays them out again steady, reversed (every row moves) and
// reversed back with the last 20 rows' text edited.
Probe run(std::uint64_t rows, const char* label) {
    const LayoutViewport viewport{600.0f, 800.0f};
    const auto measurer = std::make_shared<tessera::ui::text::StubTextMeasurer>();
    tessera::ui::text::TextMeasureCache cache(measurer, 8192);
    std::vector<std::uint64_t> order;
    for (std::uint64_t key = 0; key < rows; ++key) {
        order.push_back(key);
    }
    RetainedTree tree;
    LayoutResult result;
    tree.layout_into(result, list(order, rows), viewport, cache);
    const auto measure_pass = [&](const char* step, const LayoutInput& input) {
        const perf::CounterSnapshot before = perf::snapshot();
        tree.layout_into(result, input, viewport, cache);
        const perf::CounterSnapshot moved = perf::delta(before, perf::snapshot());
        print((std::string(label) + " " + step).c_str(), moved);
        return moved;
    };
    Probe probe;
    probe.steady = measure_pass("steady", list(order, rows));
    std::reverse(order.begin(), order.end());
    probe.reordered = measure_pass("reversed", list(order, rows));
    std::reverse(order.begin(), order.end());
    probe.edited = measure_pass("reversed back, 20 rows edited", list(order, rows - 20));
    return probe;
}

} // namespace

int main() {
    tessera::ui::layout::enable_yoga_event_counters();
    const Probe small = run(300, "300 rows:");
    const Probe large = run(1200, "1200 rows:");
    using perf::Counter;

    bool ok = true;
    ok &= expect(count(small.steady, Counter::LayoutNodesDirtied) == 0, "steady dirties nothing",
                 count(small.steady, Counter::LayoutNodesDirtied));
    // A reorder dirties the list container alone: the rows keep their own cache.
    ok &= expect(count(large.reordered, Counter::LayoutNodesDirtied) == 1,
                 "a reorder dirties only the container",
                 count(large.reordered, Counter::LayoutNodesDirtied));
    // Rows laid out again must not grow with the row count: Yoga answers the moved rows from their
    // layout cache (a reorder changes no row's size).
    ok &= expect(count(large.reordered, Counter::LayoutYogaLaid) <=
                     count(small.reordered, Counter::LayoutYogaLaid) + 4,
                 "rows laid out after a reorder do not scale with the row count",
                 count(large.reordered, Counter::LayoutYogaLaid));
    ok &= expect(count(large.reordered, Counter::LayoutYogaCachedLayout) >= 1200 - 10,
                 "every moved row is a cache hit",
                 count(large.reordered, Counter::LayoutYogaCachedLayout));
    // Editing 20 rows dirties their 60 text cells (Yoga propagates to the rows and the container,
    // which the counter does not count again), not the list.
    ok &= expect(count(large.edited, Counter::LayoutNodesDirtied) == 60,
                 "edits dirty the edited cells", count(large.edited, Counter::LayoutNodesDirtied));
    ok &= expect(count(large.edited, Counter::LayoutYogaLaid) <=
                     count(small.edited, Counter::LayoutYogaLaid) + 4,
                 "an edit's layout work does not scale with the row count",
                 count(large.edited, Counter::LayoutYogaLaid));
    return ok ? 0 : 1;
}
