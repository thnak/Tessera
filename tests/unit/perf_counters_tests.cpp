// SPDX-License-Identifier: MIT
//
// The whole-tree work counters (perf_counters.hpp): a bump is visible in a snapshot, a delta is
// what moved between two snapshots, and reset clears them.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/perf_counters.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    using tessera::ui::perf::Counter;
    tessera::ui::perf::reset();

    const auto before = tessera::ui::perf::snapshot();
    tessera::ui::perf::bump(Counter::StyleTreeRebuild);
    tessera::ui::perf::bump(Counter::LayoutInputNodes, 33000);
    tessera::ui::perf::bump(Counter::LayoutInputNodes, 5);
    const auto moved = tessera::ui::perf::delta(before, tessera::ui::perf::snapshot());

    check(moved[static_cast<std::size_t>(Counter::StyleTreeRebuild)] == 1, "one bump counts one");
    check(moved[static_cast<std::size_t>(Counter::LayoutInputNodes)] == 33005, "an amount adds up");
    check(moved[static_cast<std::size_t>(Counter::A11yBuild)] == 0, "an untouched counter stays 0");
    check(tessera::ui::perf::kCounterNames.size() == tessera::ui::perf::kCounterCount,
          "every counter has a name");

    // The Phase 1 names are pinned: a bench or a script keys on these strings, so a rename must
    // be a reviewed baseline change, not a quiet edit.
    check(
        tessera::ui::perf::kCounterNames[static_cast<std::size_t>(Counter::DependencyWalkVisits)] ==
            "dependency_walk_visits",
        "dependency walk visits name");
    check(tessera::ui::perf::kCounterNames[static_cast<std::size_t>(Counter::TextMeasureHit)] ==
              "text_measure_hit",
          "text measure hit name");
    check(tessera::ui::perf::kCounterNames[static_cast<std::size_t>(Counter::TextMeasureMiss)] ==
              "text_measure_miss",
          "text measure miss name");
    check(tessera::ui::perf::kCounterNames[static_cast<std::size_t>(Counter::TextMeasureEvict)] ==
              "text_measure_evict",
          "text measure evict name");
    check(tessera::ui::perf::kCounterNames[static_cast<std::size_t>(Counter::SinkShapeHit)] ==
              "sink_shape_hit",
          "sink shape hit name");
    check(tessera::ui::perf::kCounterNames[static_cast<std::size_t>(Counter::SinkShapeMiss)] ==
              "sink_shape_miss",
          "sink shape miss name");

    tessera::ui::perf::reset();
    check(tessera::ui::perf::snapshot()[static_cast<std::size_t>(Counter::LayoutInputNodes)] == 0,
          "reset clears every counter");

    return failures == 0 ? 0 : 1;
}
