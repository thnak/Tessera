// SPDX-License-Identifier: MIT
//
// Gantt model: link names, tasks on civil days in a zone, per-task and graph diagnostics.

#include "gantt_test_support.hpp"
#include "tessera/ui/chart/gantt_model.hpp"

#include <cmath>
#include <limits>

namespace {

using namespace tessera::gantt_test;
using namespace tessera::ui::chart;
using tessera::time::DateOnly;
using tessera::time::TimeZone;

bool has(const std::vector<GanttDiagnostic>& d, std::string_view code) {
    for (const auto& x : d) {
        if (x.code == code) {
            return true;
        }
    }
    return false;
}

int count(const std::vector<GanttDiagnostic>& d, std::string_view code) {
    int n = 0;
    for (const auto& x : d) {
        n += x.code == code ? 1 : 0;
    }
    return n;
}

void link_names() {
    for (const GanttLinkKind k : {GanttLinkKind::FinishToStart, GanttLinkKind::StartToStart,
                                  GanttLinkKind::FinishToFinish, GanttLinkKind::StartToFinish}) {
        expect(gantt_link_from_name(gantt_link_name(k)) == k, "link names round-trip");
    }
    expect(gantt_link_name(GanttLinkKind::StartToFinish) == "SF", "SF name");
    expect(!gantt_link_from_name("XY"), "an unknown link name is nothing");
}

void tasks_on_days() {
    const DateOnly mon = *DateOnly::make(2026, 1, 5);
    const DateOnly wed = *DateOnly::make(2026, 1, 7);
    const auto t = gantt_task_on_days("a", "Task A", mon, wed, TimeZone::utc());
    expect(t && t->start == day(0) && t->end == day(3), "Monday to Wednesday covers three days");
    const auto single = gantt_task_on_days("b", "B", mon, mon, TimeZone::utc());
    expect(single && gantt_duration_us(*single) == kDay, "one civil day is 24 hours in UTC");
    expect(!gantt_task_on_days("c", "C", wed, mon, TimeZone::utc()),
           "last before first is nothing");
    const auto offset = TimeZone::fixed_offset(7 * 3600);
    const auto local = gantt_task_on_days("d", "D", mon, mon, *offset);
    expect(local && local->start == day(0).plus_micros(-7 * tessera::time::kMicrosPerHour) &&
               gantt_duration_us(*local) == kDay,
           "+07:00 midnight is 17:00Z the day before");
    // DST: the 2026-03-08 day in a US-style zone lasts 23 hours.
    const tessera::time_test::FakeDstProvider dst;
    const TimeZone zone = TimeZone::provided(dst);
    const auto spring = gantt_task_on_days("e", "E", *DateOnly::make(2026, 3, 8),
                                           *DateOnly::make(2026, 3, 8), zone);
    expect(spring && gantt_duration_us(*spring) == 23 * tessera::time::kMicrosPerHour,
           "the spring-forward day is 23 hours");
}

void duration() {
    GanttTask m = task("m", 2, 5);
    m.milestone = true;
    expect(gantt_duration_us(m) == 0, "a milestone has no duration");
    GanttTask inverted = task("i", 5, 1);
    inverted.end = day(2);
    expect(gantt_duration_us(inverted) == 0, "an inverted range has no duration");
    GanttTask huge;
    huge.start = tessera::time::Instant::min();
    huge.end = tessera::time::Instant::max();
    expect(gantt_duration_us(huge) == std::numeric_limits<std::int64_t>::max(),
           "an overflowing duration saturates");
}

void validation() {
    std::vector<GanttTask> ok{task("a", 0, 2), task("b", 2, 3)};
    after(ok[1], "a");
    expect(validate_gantt_tasks(ok).empty(), "a valid project has no diagnostics");

    std::vector<GanttTask> bad{task("a", 0, 2), task("a", 1, 1), task("", 0, 1)};
    bad[0].progress = 1.5f;
    bad[1].progress = std::nanf("");
    bad[2].end = day(-3);
    GanttTask milestone = task("m", 3, 4);
    milestone.milestone = true;
    bad.push_back(milestone);
    after(bad[1], "nope");
    const auto d = validate_gantt_tasks(bad);
    expect(has(d, kGanttDuplicateId), "a duplicate id is reported");
    expect(has(d, kGanttEmptyId), "an empty id is reported");
    expect(has(d, kGanttRange), "an inverted range is reported");
    expect(count(d, kGanttProgress) == 2, "progress above 1 and NaN are reported");
    expect(has(d, kGanttMilestone), "a milestone with a different end is reported");
    expect(has(d, kGanttUnknownDependency), "an unknown dependency is reported");
    expect(!has(d, kGanttCycle), "no cycle here");
    expect(kGanttCycle == "TESSERA_CHART_GANTT_CYCLE", "the cycle code is stable");
}

void cycles() {
    std::vector<GanttTask> t{task("a", 0, 1), task("b", 1, 1), task("c", 2, 1)};
    after(t[0], "c");
    after(t[1], "a");
    after(t[2], "b");
    const auto d = validate_gantt_tasks(t);
    expect(count(d, kGanttCycle) == 1, "a three task cycle is one diagnostic");
    for (const auto& x : d) {
        if (x.code == kGanttCycle) {
            expect(x.message.find("a") != std::string::npos &&
                       x.message.find("->") != std::string::npos,
                   "the message names the tasks");
        }
    }
    std::vector<GanttTask> self{task("s", 0, 1)};
    after(self[0], "s");
    expect(count(validate_gantt_tasks(self), kGanttCycle) == 1, "a self dependency is a cycle");
}

} // namespace

int main() {
    link_names();
    tasks_on_days();
    duration();
    validation();
    cycles();
    return tessera::time_test::finish("gantt_model");
}
