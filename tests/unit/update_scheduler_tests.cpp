// SPDX-License-Identifier: MIT
//
// UpdateScheduler (issue #5): batching, parent-before-child order, wake edges, re-entrant dirtying
// with a bounded pass budget, detach during a flush, and the headless no-op while detached.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <vector>

namespace {

using tessera::ui::UpdateScheduler;
using tessera::ui::UpdateTicket;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "update_scheduler: " << message << "\n";
    }
    return condition;
}

struct Probe {
    UpdateTicket ticket;
    std::vector<std::string>* log = nullptr;
    std::string name;
    int updates = 0;
    // Re-dirty this ticket from its own update this many times.
    int redirty = 0;
    UpdateTicket* also = nullptr;
    UpdateScheduler* detach_from = nullptr;
    UpdateTicket* detach_target = nullptr;

    Probe(std::vector<std::string>& sink, std::string label)
        : log(&sink),
          name(std::move(label)) {
        ticket.context = this;
        ticket.update = [](void* context) {
            auto* self = static_cast<Probe*>(context);
            ++self->updates;
            self->log->push_back(self->name);
            if (self->redirty > 0) {
                --self->redirty;
                self->ticket.schedule();
            }
            if (self->also != nullptr) {
                self->also->schedule();
                self->also = nullptr;
            }
            if (self->detach_from != nullptr) {
                self->detach_from->detach(*self->detach_target);
                self->detach_from = nullptr;
            }
        };
    }
};

struct WakeCounter {
    int wakes = 0;
};

void wake(void* context) {
    ++static_cast<WakeCounter*>(context)->wakes;
}

bool detached_is_noop() {
    std::vector<std::string> log;
    Probe probe(log, "a");
    probe.ticket.schedule();
    return expect(!probe.ticket.queued(), "a detached ticket is never queued") &&
           expect(probe.updates == 0, "a detached ticket never updates");
}

bool held_mark_runs_once_attached() {
    std::vector<std::string> log;
    Probe probe(log, "a");
    probe.ticket.schedule_or_hold();
    UpdateScheduler scheduler;
    WakeCounter counter;
    scheduler.set_wake(&wake, &counter);
    scheduler.attach(probe.ticket);
    bool ok = expect(counter.wakes == 1, "attaching a held ticket wakes the loop");
    scheduler.flush();
    ok = expect(probe.updates == 1, "a held mark runs at the first flush") && ok;
    scheduler.detach(probe.ticket);
    scheduler.attach(probe.ticket);
    scheduler.flush();
    return expect(probe.updates == 1, "a held mark is consumed once") && ok;
}

bool batches_and_wakes_once() {
    std::vector<std::string> log;
    UpdateScheduler scheduler;
    WakeCounter counter;
    scheduler.set_wake(&wake, &counter);
    Probe probe(log, "a");
    scheduler.attach(probe.ticket);
    probe.ticket.schedule();
    probe.ticket.schedule();
    probe.ticket.schedule();
    if (!expect(counter.wakes == 1, "three setters wake the loop once (dirty edge)") ||
        !expect(scheduler.pending(), "scheduler is pending") ||
        !expect(probe.updates == 0, "scheduling never runs the update inline")) {
        return false;
    }
    const auto stats = scheduler.flush();
    if (!expect(probe.updates == 1 && stats.updated == 1, "one update for three setters") ||
        !expect(!scheduler.pending(), "flush clears pending") ||
        !expect(scheduler.flush().updated == 0, "an idle flush does nothing")) {
        return false;
    }
    probe.ticket.schedule();
    return expect(counter.wakes == 2, "the next dirty edge wakes again");
}

bool parent_before_child() {
    std::vector<std::string> log;
    UpdateScheduler scheduler;
    Probe parent(log, "parent");
    Probe child(log, "child");
    scheduler.attach(parent.ticket); // mount order
    scheduler.attach(child.ticket);
    child.ticket.schedule();
    parent.ticket.schedule();
    scheduler.flush();
    return expect(log.size() == 2 && log[0] == "parent" && log[1] == "child",
                  "flush follows attach order, not scheduling order");
}

// ADR-056 decision 4: a parent that schedules its child (attached later) from its own update does
// not cost a second pass, because the child is still ahead in the pass that is running.
bool scheduling_a_later_ticket_costs_no_extra_pass() {
    std::vector<std::string> log;
    UpdateScheduler scheduler;
    Probe parent(log, "parent");
    Probe child(log, "child");
    Probe grandchild(log, "grandchild");
    scheduler.attach(parent.ticket);
    scheduler.attach(child.ticket);
    scheduler.attach(grandchild.ticket);
    parent.also = &child.ticket;
    child.also = &grandchild.ticket;
    parent.ticket.schedule();
    const auto stats = scheduler.flush();
    bool ok =
        expect(log.size() == 3 && log[0] == "parent" && log[1] == "child" && log[2] == "grandchild",
               "a scheduled child runs after its parent, in the same flush");
    ok = expect(stats.passes == 1 && stats.updated == 3,
                "scheduling later tickets from an update runs one pass") &&
         ok;
    ok = expect(!scheduler.pending(), "nothing is left pending") && ok;
    return ok;
}

bool reentrant_dirty_within_budget() {
    std::vector<std::string> log;
    UpdateScheduler scheduler(4);
    Probe first(log, "first");
    Probe second(log, "second");
    scheduler.attach(first.ticket);
    scheduler.attach(second.ticket);
    // `second` dirties `first`, which was already flushed this pass: it must run again.
    second.also = &first.ticket;
    second.ticket.schedule();
    const auto stats = scheduler.flush();
    return expect(first.updates == 1 && second.updates == 1,
                  "an earlier ticket dirtied later runs in the next pass") &&
           expect(stats.passes == 2, "two passes") &&
           expect(!stats.pass_limit_hit, "no cycle reported");
}

bool cycle_hits_the_pass_limit() {
    std::vector<std::string> log;
    UpdateScheduler scheduler(3);
    WakeCounter counter;
    scheduler.set_wake(&wake, &counter);
    Probe probe(log, "loop");
    probe.redirty = 100;
    scheduler.attach(probe.ticket);
    probe.ticket.schedule();
    const auto stats = scheduler.flush();
    if (!expect(stats.pass_limit_hit && stats.passes == 3, "the pass budget bounds a cycle") ||
        !expect(probe.updates == 3, "exactly one update per pass") ||
        !expect(scheduler.pending() && probe.ticket.queued(), "the dirty mark survives") ||
        !expect(scheduler.pass_limit_hits() == 1, "the cycle is counted") ||
        !expect(counter.wakes == 2, "a frame is requested to continue")) {
        return false;
    }
    probe.redirty = 0;
    scheduler.flush();
    return expect(!scheduler.pending(), "a later flush drains once the cycle ends");
}

bool detach_during_flush() {
    std::vector<std::string> log;
    UpdateScheduler scheduler;
    Probe parent(log, "parent");
    Probe child(log, "child");
    scheduler.attach(parent.ticket);
    scheduler.attach(child.ticket);
    parent.detach_from = &scheduler;
    parent.detach_target = &child.ticket; // the parent unmounts its child
    parent.ticket.schedule();
    child.ticket.schedule();
    scheduler.flush();
    return expect(child.updates == 0, "a ticket detached mid-flush does not update") &&
           expect(!child.ticket.attached(), "the child is detached") &&
           expect(scheduler.attached_count() == 1, "the registry no longer holds the child");
}

} // namespace

// tick(): steps only the tickets that animate, returns whether any still moves, and wakes the loop
// while one does so the next frame is requested.
bool tick_steps_animating_tickets() {
    struct Mover {
        UpdateTicket ticket;
        double total = 0.0;
        int remaining = 2;
    };
    UpdateScheduler scheduler;
    WakeCounter wakes;
    scheduler.set_wake(&wake, &wakes);
    Mover mover;
    mover.ticket.context = &mover;
    mover.ticket.tick = [](void* context, double dt) {
        auto* self = static_cast<Mover*>(context);
        self->total += dt;
        return --self->remaining > 0;
    };
    UpdateTicket plain;
    scheduler.attach(plain);
    scheduler.attach(mover.ticket);

    bool ok = expect(scheduler.tick(0.25), "an animating ticket keeps the scheduler animating");
    ok = expect(wakes.wakes == 1, "an animating tick wakes the loop") && ok;
    ok = expect(!scheduler.tick(0.25), "the last step reports it is done") && ok;
    ok = expect(wakes.wakes == 1, "a finished tick does not wake again") && ok;
    ok = expect(mover.total == 0.5, "each tick delivered its dt") && ok;
    ok = expect(!scheduler.tick(-1.0) && mover.total == 0.5, "a negative dt is ignored") && ok;
    scheduler.detach(mover.ticket);
    mover.remaining = 5;
    ok = expect(!scheduler.tick(0.25) && mover.total == 0.5, "a detached ticket is not ticked") &&
         ok;
    return ok;
}

// set_reduced_motion(): reaches attached tickets on a change, a ticket attached later gets the
// current value, and an unchanged value is not re-sent.
bool reduced_motion_reaches_tickets() {
    struct Listener {
        UpdateTicket ticket;
        int calls = 0;
        bool last = false;
    };
    const auto make = [](Listener& listener) {
        listener.ticket.context = &listener;
        listener.ticket.motion = [](void* context, bool reduced) {
            auto* self = static_cast<Listener*>(context);
            ++self->calls;
            self->last = reduced;
        };
    };
    UpdateScheduler scheduler;
    Listener early;
    make(early);
    scheduler.attach(early.ticket);
    UpdateTicket plain;
    scheduler.attach(plain);

    scheduler.set_reduced_motion(true);
    bool ok = expect(scheduler.reduced_motion() && early.calls == 1 && early.last,
                     "an attached ticket hears the change");
    scheduler.set_reduced_motion(true);
    ok = expect(early.calls == 1, "an unchanged preference is not re-sent") && ok;

    Listener late;
    make(late);
    scheduler.attach(late.ticket);
    ok = expect(late.calls == 1 && late.last, "a ticket attached later gets the current value") &&
         ok;
    scheduler.set_reduced_motion(false);
    ok = expect(!scheduler.reduced_motion() && early.calls == 2 && !early.last && late.calls == 2,
                "turning it off reaches every ticket") &&
         ok;
    Listener fresh;
    make(fresh);
    scheduler.attach(fresh.ticket);
    ok = expect(fresh.calls == 0, "nothing is sent when the preference is off") && ok;
    return ok;
}

// sync_layout() (issue #1218): runs only tickets with a sync hook, in attach order, reports whether
// any window changed, and skips a detached ticket.
bool sync_layout_runs_sync_hooks() {
    struct Syncer {
        UpdateTicket ticket;
        int calls = 0;
        bool changed = false;
    };
    const auto make = [](Syncer& syncer) {
        syncer.ticket.context = &syncer;
        syncer.ticket.sync = [](void* context) {
            auto* self = static_cast<Syncer*>(context);
            ++self->calls;
            return self->changed;
        };
    };
    UpdateScheduler scheduler;
    Syncer first;
    Syncer second;
    make(first);
    make(second);
    UpdateTicket plain;
    scheduler.attach(plain);
    scheduler.attach(first.ticket);
    scheduler.attach(second.ticket);

    bool ok = expect(!scheduler.sync_layout(), "no window changed: false");
    ok = expect(first.calls == 1 && second.calls == 1, "every hook ran once") && ok;
    second.changed = true;
    ok = expect(scheduler.sync_layout(), "one changed window reports true") && ok;
    ok = expect(first.calls == 2 && second.calls == 2, "a true result does not skip later hooks") &&
         ok;
    scheduler.detach(second.ticket);
    ok = expect(!scheduler.sync_layout() && second.calls == 2, "a detached ticket is not synced") &&
         ok;
    return ok;
}

// run_idle() (ADR-087 slice 6, `mount="idle"`): one unit of deferred work per call, from the first
// ticket that has some, in attach order; true while a unit ran, false once nothing is left.
bool run_idle_does_one_unit_per_call() {
    struct Worker {
        UpdateTicket ticket;
        int remaining = 0;
        int done = 0;
    };
    const auto make = [](Worker& worker) {
        worker.ticket.context = &worker;
        worker.ticket.idle = [](void* context) {
            auto* self = static_cast<Worker*>(context);
            if (self->remaining == 0) {
                return false;
            }
            --self->remaining;
            ++self->done;
            return true;
        };
    };
    UpdateScheduler scheduler;
    UpdateTicket plain;
    Worker first;
    Worker second;
    first.remaining = 2;
    second.remaining = 1;
    make(first);
    make(second);
    scheduler.attach(plain);
    scheduler.attach(first.ticket);
    scheduler.attach(second.ticket);

    bool ok = expect(scheduler.run_idle() && first.done == 1 && second.done == 0,
                     "the first ticket with work runs, one unit");
    ok = expect(scheduler.run_idle() && first.done == 2 && second.done == 0,
                "the same ticket continues until it has nothing left") &&
         ok;
    ok = expect(scheduler.run_idle() && second.done == 1, "then the next ticket's unit runs") && ok;
    ok = expect(!scheduler.run_idle(), "false once no ticket has deferred work") && ok;
    return ok;
}

// A scene mounts a ticket per component but only a few have a tick, sync or idle hook: the hook
// loops visit those, and a detach leaves the attach order of the rest alone (no erase from the
// middle of a vector per component when a page is torn down).
struct Hooked {
    UpdateTicket ticket;
    int ticks = 0;
    int syncs = 0;
    int idles = 0;
    int updates = 0;
    std::vector<int>* order = nullptr;
    int label = 0;
};

bool plain_tickets_cost_the_hook_loops_nothing() {
    UpdateScheduler scheduler;
    std::vector<Hooked> tickets(2000);
    std::vector<int> order;
    for (int i = 0; i < 2000; ++i) {
        Hooked& hooked = tickets[static_cast<std::size_t>(i)];
        hooked.order = &order;
        hooked.label = i;
        hooked.ticket.context = &hooked;
        hooked.ticket.update = [](void* context) {
            auto* self = static_cast<Hooked*>(context);
            ++self->updates;
            self->order->push_back(self->label);
        };
        if (i == 702) {
            hooked.ticket.tick = [](void* context, double) {
                ++static_cast<Hooked*>(context)->ticks;
                return false;
            };
        }
        if (i == 1300) {
            hooked.ticket.sync = [](void* context) {
                ++static_cast<Hooked*>(context)->syncs;
                return false;
            };
            hooked.ticket.idle = [](void* context) {
                ++static_cast<Hooked*>(context)->idles;
                return false;
            };
        }
        scheduler.attach(hooked.ticket);
    }
    (void)scheduler.tick(0.016);
    (void)scheduler.sync_layout();
    (void)scheduler.run_idle();
    bool ok =
        expect(tickets[702].ticks == 1 && tickets[1300].syncs == 1 && tickets[1300].idles == 1,
               "each hook ran once on its ticket") &&
        expect(scheduler.attached_count() == 2000, "every ticket is attached");

    // Tear down most of the scene in an odd order, as a page leaving does.
    for (int i = 1999; i >= 0; i -= 2) {
        scheduler.detach(tickets[static_cast<std::size_t>(i)].ticket);
    }
    for (int i = 0; i < 2000; i += 4) {
        scheduler.detach(tickets[static_cast<std::size_t>(i)].ticket);
    }
    ok = ok && expect(scheduler.attached_count() == 500, "500 tickets are left");
    (void)scheduler.tick(0.016);
    ok = ok &&
         expect(tickets[702].ticks == 2, "a surviving ticket still ticks after the detaches") &&
         expect(tickets[1300].syncs == 1, "the detached ticket's hooks are gone");
    for (Hooked& hooked : tickets) {
        if (hooked.ticket.attached()) {
            hooked.ticket.schedule();
        }
    }
    (void)scheduler.flush();
    bool ascending = order.size() == 500;
    for (std::size_t i = 1; i < order.size(); ++i) {
        ascending = ascending && order[i - 1] < order[i];
    }
    ok = ok && expect(ascending, "the survivors flush in attach order");
    // A ticket attached after the detaches takes a place at the end and gets its hooks.
    Hooked late;
    late.order = &order;
    late.ticket.context = &late;
    late.ticket.tick = [](void* context, double) {
        ++static_cast<Hooked*>(context)->ticks;
        return false;
    };
    scheduler.attach(late.ticket);
    (void)scheduler.tick(0.016);
    ok = ok && expect(late.ticks == 1 && scheduler.attached_count() == 501,
                      "a ticket attached later joins the hook list");
    for (Hooked& hooked : tickets) {
        scheduler.detach(hooked.ticket);
    }
    scheduler.detach(late.ticket);
    return ok && expect(scheduler.attached_count() == 0, "everything detaches");
}

int main() {
    if (!plain_tickets_cost_the_hook_loops_nothing()) {
        return 12;
    }
    if (!run_idle_does_one_unit_per_call()) {
        return 11;
    }
    if (!sync_layout_runs_sync_hooks()) {
        return 10;
    }
    if (!reduced_motion_reaches_tickets()) {
        return 8;
    }
    if (!tick_steps_animating_tickets()) {
        return 7;
    }
    if (!detached_is_noop()) {
        return 1;
    }
    if (!held_mark_runs_once_attached()) {
        return 13;
    }
    if (!batches_and_wakes_once()) {
        return 2;
    }
    if (!parent_before_child()) {
        return 3;
    }
    if (!scheduling_a_later_ticket_costs_no_extra_pass()) {
        return 9;
    }
    if (!reentrant_dirty_within_budget()) {
        return 4;
    }
    if (!cycle_hits_the_pass_limit()) {
        return 5;
    }
    if (!detach_during_flush()) {
        return 6;
    }
    tessera::testing::out() << "update_scheduler: ok\n";
    return 0;
}
