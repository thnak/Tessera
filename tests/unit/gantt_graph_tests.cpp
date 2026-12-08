// SPDX-License-Identifier: MIT
//
// Gantt dependency graph: topological order, cycle detection, and the critical path for all four
// link kinds with lag (hand-computed schedules), plus a 5,000-task determinism and size check.

#include "gantt_test_support.hpp"
#include "tessera/ui/chart/gantt_graph.hpp"

#include <algorithm>
#include <cstdint>

namespace {

using namespace tessera::gantt_test;
using namespace tessera::ui::chart;

std::size_t pos_of(const GanttGraph& g, std::uint32_t task) {
    return static_cast<std::size_t>(std::find(g.order.begin(), g.order.end(), task) -
                                    g.order.begin());
}

void topology() {
    std::vector<GanttTask> t{task("d", 0, 1), task("b", 0, 1), task("c", 0, 1), task("a", 0, 1)};
    after(t[0], "b");
    after(t[0], "c");
    after(t[1], "a");
    after(t[2], "a");
    const GanttGraph g = build_gantt_graph(t);
    expect(g.acyclic() && g.order.size() == 4, "an acyclic graph orders every task");
    expect(pos_of(g, 3) < pos_of(g, 1) && pos_of(g, 3) < pos_of(g, 2), "a comes before b and c");
    expect(pos_of(g, 1) < pos_of(g, 0) && pos_of(g, 2) < pos_of(g, 0), "b and c come before d");
    expect(g.index_of("c") == 2 && g.index_of("zz") == -1, "index_of finds ids");
    expect(g.preds[0].size() == 2 && g.succs[3].size() == 2, "edges are stored both ways");
}

void cycle_report() {
    // x -> y -> z -> y: the cycle is y and z; x merely leads into it.
    std::vector<GanttTask> t{task("x", 0, 1), task("y", 0, 1), task("z", 0, 1), task("w", 0, 1)};
    after(t[1], "x");
    after(t[1], "z");
    after(t[2], "y");
    after(t[3], "z");
    const GanttGraph g = build_gantt_graph(t);
    expect(!g.acyclic(), "a cycle is detected");
    expect(g.cycle.size() == 2, "the reported cycle is the two task loop");
    std::vector<std::uint32_t> sorted = g.cycle;
    std::sort(sorted.begin(), sorted.end());
    expect(sorted[0] == 1 && sorted[1] == 2, "the cycle holds y and z");
    expect(g.diagnostics.size() == 1 && g.diagnostics[0].code == kGanttCycle,
           "one cycle diagnostic");
    const GanttCriticalPath cp = compute_gantt_critical_path(t, g);
    expect(!cp.valid && cp.chain.empty(), "no critical path through a cycle");
}

void classic_network() {
    // A(3) -> B(2) and C(4); B, C -> D(1). Longest path A, C, D = 8 days; B has 2 days of slack.
    std::vector<GanttTask> t{task("A", 0, 3), task("B", 0, 2), task("C", 0, 4), task("D", 0, 1)};
    after(t[1], "A");
    after(t[2], "A");
    after(t[3], "B");
    after(t[3], "C");
    const GanttGraph g = build_gantt_graph(t);
    const GanttCriticalPath cp = compute_gantt_critical_path(t, g);
    expect(cp.valid && cp.duration_us == 8 * kDay, "the longest path is eight days");
    expect(cp.critical[0] && !cp.critical[1] && cp.critical[2] && cp.critical[3],
           "A, C and D are critical; B is not");
    expect(cp.slack_us[1] == 2 * kDay && cp.slack_us[0] == 0, "B has two days of slack");
    expect(cp.early_start_us[3] == 7 * kDay && cp.late_start_us[1] == 5 * kDay,
           "early and late starts match the hand calculation");
    expect(cp.chain == std::vector<std::uint32_t>({0, 2, 3}), "the chain is A, C, D");
}

void link_kinds() {
    // A is 4 days long and starts at 0.
    const auto es_of = [](GanttLinkKind kind, std::int64_t lag_days, std::int64_t b_days) {
        std::vector<GanttTask> t{task("A", 0, 4), task("B", 0, b_days)};
        after(t[1], "A", kind, lag_days);
        const GanttGraph g = build_gantt_graph(t);
        return compute_gantt_critical_path(t, g).early_start_us[1];
    };
    expect(es_of(GanttLinkKind::FinishToStart, 0, 2) == 4 * kDay, "FS: starts when A ends");
    expect(es_of(GanttLinkKind::FinishToStart, 1, 2) == 5 * kDay, "FS with a day of lag");
    expect(es_of(GanttLinkKind::FinishToStart, -1, 2) == 3 * kDay, "FS with a day of lead");
    expect(es_of(GanttLinkKind::StartToStart, 1, 2) == 1 * kDay, "SS: starts a day after A starts");
    expect(es_of(GanttLinkKind::FinishToFinish, 0, 2) == 2 * kDay, "FF: ends with A (4 - 2)");
    expect(es_of(GanttLinkKind::StartToFinish, 5, 2) == 3 * kDay,
           "SF: ends 5 days after A starts (5 - 2)");
}

void parallel_critical() {
    // Two equal chains: both are critical, the chain picks the lowest index first.
    std::vector<GanttTask> t{task("a", 0, 2), task("b", 0, 2), task("c", 0, 2), task("d", 0, 2)};
    after(t[2], "a");
    after(t[3], "b");
    const GanttGraph g = build_gantt_graph(t);
    const GanttCriticalPath cp = compute_gantt_critical_path(t, g);
    expect(cp.duration_us == 4 * kDay, "two chains of four days");
    expect(cp.critical[0] && cp.critical[1] && cp.critical[2] && cp.critical[3],
           "equal chains are all critical");
    expect(cp.chain == std::vector<std::uint32_t>({0, 2}), "the chain is the lowest-index one");
    GanttTask m = task("m", 0, 0);
    m.milestone = true;
    std::vector<GanttTask> with_m{task("p", 0, 3), m};
    after(with_m[1], "p");
    const GanttGraph gm = build_gantt_graph(with_m);
    const GanttCriticalPath cm = compute_gantt_critical_path(with_m, gm);
    expect(cm.duration_us == 3 * kDay && cm.critical[1] != 0, "a milestone at the end is critical");
}

void large_project() {
    constexpr std::uint32_t kN = 5000;
    std::vector<GanttTask> t;
    t.reserve(kN);
    for (std::uint32_t i = 0; i < kN; ++i) {
        t.push_back(task("t" + std::to_string(i), 0, 1 + static_cast<std::int64_t>(i % 3)));
        if (i >= 1) {
            after(t.back(), "t" + std::to_string(i - 1));
        }
        if (i >= 3 && i % 7 == 0) {
            after(t.back(), "t" + std::to_string(i - 3), GanttLinkKind::StartToStart, 1);
        }
    }
    const GanttGraph g = build_gantt_graph(t);
    expect(g.acyclic() && g.order.size() == kN, "a 5,000 task project orders fully");
    const GanttCriticalPath a = compute_gantt_critical_path(t, g);
    const GanttCriticalPath b = compute_gantt_critical_path(t, build_gantt_graph(t));
    std::int64_t total = 0;
    for (std::uint32_t i = 0; i < kN; ++i) {
        total += (1 + static_cast<std::int64_t>(i % 3)) * kDay;
    }
    expect(a.valid && a.duration_us == total, "a chain's critical length is the sum of durations");
    expect(a.chain.size() == kN, "the whole chain is critical");
    expect(a.chain == b.chain && a.slack_us == b.slack_us && a.duration_us == b.duration_us,
           "the critical path is deterministic");
}

} // namespace

int main() {
    topology();
    cycle_report();
    classic_network();
    link_kinds();
    parallel_critical();
    large_project();
    return tessera::time_test::finish("gantt_graph");
}
