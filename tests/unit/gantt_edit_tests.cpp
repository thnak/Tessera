// SPDX-License-Identifier: MIT
//
// Gantt scheduling and editing: pushing dependents for the four link kinds, move / resize with
// snapping, minimum duration, windows and predecessor limits, milestones, cycles.

#include "gantt_test_support.hpp"
#include "tessera/ui/chart/gantt_edit.hpp"

#include <algorithm>

namespace {

using namespace tessera::gantt_test;
using namespace tessera::ui::chart;

bool has(const std::vector<std::uint32_t>& v, std::uint32_t x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

std::vector<GanttTask> chain() {
    // a: days 0-2, b FS after a: 2-5, c FS after b: 5-6, d (unrelated): 0-1
    std::vector<GanttTask> t{task("a", 0, 2), task("b", 2, 3), task("c", 5, 1), task("d", 0, 1)};
    after(t[1], "a");
    after(t[2], "b");
    return t;
}

void push_all_kinds() {
    const auto pushed_start = [](GanttLinkKind kind, std::int64_t lag) {
        std::vector<GanttTask> t{task("a", 0, 4), task("b", 0, 2)};
        after(t[1], "a", kind, lag);
        const GanttGraph g = build_gantt_graph(t);
        t[0].start = day(3); // a moves three days later: 3..7
        t[0].end = day(7);
        (void)gantt_push_dependents(t, g, 0);
        return t[1].start;
    };
    expect(pushed_start(GanttLinkKind::FinishToStart, 0) == day(7), "FS: b starts when a ends");
    expect(pushed_start(GanttLinkKind::FinishToStart, 1) == day(8), "FS with lag");
    expect(pushed_start(GanttLinkKind::StartToStart, 0) == day(3), "SS: b starts with a");
    expect(pushed_start(GanttLinkKind::FinishToFinish, 0) == day(5), "FF: b ends with a (7 - 2)");
    expect(pushed_start(GanttLinkKind::StartToFinish, 4) == day(5),
           "SF: b ends at a start + 4 (7 - 2)");
}

void push_chain() {
    auto t = chain();
    const GanttGraph g = build_gantt_graph(t);
    t[0].start = day(2);
    t[0].end = day(4);
    const auto changed = gantt_push_dependents(t, g, 0);
    expect(changed.size() == 2 && has(changed, 1) && has(changed, 2), "b and c move; d does not");
    expect(t[1].start == day(4) && t[1].end == day(7), "b keeps its three days");
    expect(t[2].start == day(7) && t[2].end == day(8), "c follows b");
    expect(t[3].start == day(0), "an unrelated task stays");
    // Moving a earlier does not pull the dependents back.
    t[0].start = day(0);
    t[0].end = day(2);
    expect(gantt_push_dependents(t, g, 0).empty() && t[1].start == day(4),
           "dependents never move earlier");
    // A dependent with slack does not move.
    auto slack = chain();
    slack[1].start = day(4);
    slack[1].end = day(7);
    slack[2].start = day(9);
    slack[2].end = day(10);
    const GanttGraph gs = build_gantt_graph(slack);
    slack[0].start = day(1);
    slack[0].end = day(3);
    expect(gantt_push_dependents(slack, gs, 0).empty(), "a task already late enough stays");
}

void cyclic_is_untouched() {
    std::vector<GanttTask> t{task("a", 0, 1), task("b", 1, 1)};
    after(t[0], "b");
    after(t[1], "a");
    const GanttGraph g = build_gantt_graph(t);
    expect(gantt_push_dependents(t, g, 0).empty(), "a cyclic project is not rescheduled");
    const auto r = apply_gantt_edit(t, g, 0, GanttEditKind::Move, kDay);
    expect(r.status == GanttEditStatus::Cyclic && t[0].start == day(0),
           "an edit on a cycle is refused");
}

void move_edits() {
    auto t = chain();
    const GanttGraph g = build_gantt_graph(t);
    auto r = apply_gantt_edit(t, g, 0, GanttEditKind::Move, 2 * kDay + kDay / 3);
    expect(r.status == GanttEditStatus::Applied && !r.clamped, "a move applies");
    expect(t[0].start == day(2) && t[0].end == day(4), "the delta snaps to whole days");
    expect(r.changed.size() == 3 && r.changed[0] == 0 && has(r.changed, 1) && has(r.changed, 2),
           "the edited task is listed first, then the pushed dependents");
    expect(t[1].start == day(4) && t[2].start == day(7), "dependents were pushed");

    r = apply_gantt_edit(t, g, 3, GanttEditKind::Move, kDay / 4);
    expect(r.status == GanttEditStatus::Unchanged && t[3].start == day(0),
           "a quarter day snaps to nothing");

    GanttEditConstraints free_form;
    free_form.snap_us = 0;
    r = apply_gantt_edit(t, g, 3, GanttEditKind::Move, kDay / 4, free_form);
    expect(r.status == GanttEditStatus::Applied &&
               t[3].start.micros() == day(0).micros() + kDay / 4,
           "no snapping moves by the exact delta");

    // Predecessor limit: c (after b) cannot move before b ends.
    auto u = chain();
    const GanttGraph gu = build_gantt_graph(u);
    u[2].start = day(6);
    u[2].end = day(7);
    r = apply_gantt_edit(u, gu, 2, GanttEditKind::Move, -4 * kDay);
    expect(r.status == GanttEditStatus::Applied && r.clamped && u[2].start == day(5),
           "c stops at the end of b");
    GanttEditConstraints loose;
    loose.respect_predecessors = false;
    r = apply_gantt_edit(u, gu, 2, GanttEditKind::Move, -4 * kDay, loose);
    expect(u[2].start == day(1), "without the limit c moves freely");

    // Window.
    auto w = chain();
    const GanttGraph gw = build_gantt_graph(w);
    GanttEditConstraints window;
    window.not_before = day(0);
    window.not_after = day(10);
    r = apply_gantt_edit(w, gw, 3, GanttEditKind::Move, -5 * kDay, window);
    expect(r.status == GanttEditStatus::Unchanged && r.clamped, "already at the window start");
    r = apply_gantt_edit(w, gw, 3, GanttEditKind::Move, 30 * kDay, window);
    expect(r.status == GanttEditStatus::Applied && r.clamped && w[3].end == day(10),
           "a move stops at the window end");
    window.not_after = day(0);
    r = apply_gantt_edit(w, gw, 0, GanttEditKind::Move, kDay, window);
    expect(r.status == GanttEditStatus::InvalidEdit, "a window smaller than the task is invalid");
}

void resize_edits() {
    auto t = chain();
    const GanttGraph g = build_gantt_graph(t);
    // Resize the end of a from 2 to 4 days: b is pushed.
    auto r = apply_gantt_edit(t, g, 0, GanttEditKind::ResizeEnd, 2 * kDay);
    expect(r.status == GanttEditStatus::Applied && t[0].end == day(4) && t[0].start == day(0),
           "resize end extends");
    expect(t[1].start == day(4), "a longer predecessor pushes its successor");
    // Shrink below the minimum duration: clamped to one day.
    r = apply_gantt_edit(t, g, 0, GanttEditKind::ResizeEnd, -10 * kDay);
    expect(r.clamped && t[0].end == day(1), "the minimum duration stops a shrink");
    // Resize start: later start shortens, earlier start lengthens.
    r = apply_gantt_edit(t, g, 1, GanttEditKind::ResizeStart, -5 * kDay);
    expect(r.clamped && t[1].start == day(1), "b cannot start before a ends (day 1 now)");
    r = apply_gantt_edit(t, g, 1, GanttEditKind::ResizeStart, 10 * kDay);
    expect(r.clamped && t[1].end.micros() - t[1].start.micros() == kDay,
           "start stops one day before the end");
    // Milestones only move.
    GanttTask m = task("m", 3, 0);
    m.milestone = true;
    std::vector<GanttTask> ms{m};
    const GanttGraph gm = build_gantt_graph(ms);
    expect(apply_gantt_edit(ms, gm, 0, GanttEditKind::ResizeEnd, kDay).status ==
               GanttEditStatus::InvalidEdit,
           "a milestone cannot be resized");
    expect(apply_gantt_edit(ms, gm, 0, GanttEditKind::Move, 2 * kDay).status ==
                   GanttEditStatus::Applied &&
               ms[0].start == day(5),
           "a milestone moves");
    expect(apply_gantt_edit(ms, gm, 7, GanttEditKind::Move, kDay).status ==
               GanttEditStatus::InvalidTask,
           "an index out of range is invalid");
}

void end_links_limit_resize() {
    // b must finish with a (FF): ending b before a ends is refused.
    std::vector<GanttTask> t{task("a", 0, 5), task("b", 2, 3)};
    after(t[1], "a", GanttLinkKind::FinishToFinish);
    const GanttGraph g = build_gantt_graph(t);
    const auto r = apply_gantt_edit(t, g, 1, GanttEditKind::ResizeEnd, -2 * kDay);
    expect(r.status == GanttEditStatus::Unchanged && r.clamped && t[1].end == day(5),
           "FF keeps b's end at or after a's end");
}

} // namespace

int main() {
    push_all_kinds();
    push_chain();
    cyclic_is_untouched();
    move_edits();
    resize_edits();
    end_links_limit_resize();
    return tessera::time_test::finish("gantt_edit");
}
