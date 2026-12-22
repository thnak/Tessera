// SPDX-License-Identifier: MIT
//
// Sync effects and timers in the preview session (ADR-104, issue #1526): a `useEffect` body
// runs whole at build and on dependency change (cleanup first), and its
// `setTimeout`/`setInterval`/`useNow` arm the session's `ManualClock` stack, fired only by
// `advance()`. The same TSX runs in native builds through `TimerHost`; here the session is
// the loop. Deterministic: session time is a counter the test advances by hand.

#include "scene_effect_timers_support.hpp"
#include "scene_platform.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace scene_timer_support;

// setTimeout fires once at its deadline, not before; the scene rebuild shows the write.
void test_timeout_fires_at_deadline() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Soon(): Node {
  const [status, setStatus] = useState<string>("waiting");
  useEffect(() => { const t = setTimeout(() => setStatus("fired"), 100); return () => clearTimeout(t); }, []);
  return (<View><Text>{status}</Text></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Soon")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    expect(text_cell(session.state(), "state::status") == "waiting", "not fired at mount");
    expect(session.pending_timers() == 1, "one timer is armed");
    session.advance(99);
    expect(text_cell(session.state(), "state::status") == "waiting", "99 ms in, not due");
    expect(session.pending_timers() == 1, "still armed");
    session.advance(1);
    expect(text_cell(session.state(), "state::status") == "fired",
           "at the deadline the callback sets state, got " +
               text_cell(session.state(), "state::status"));
    expect(session.pending_timers() == 0, "the one-shot is spent");
    expect(painted_texts(session.root()).find("fired") != std::string::npos,
           "the rebuilt scene paints the fired text");
    session.advance(500);
    expect(text_cell(session.state(), "state::status") == "fired", "does not fire again");
}

// Unmount before the deadline: the cleanup's clearTimeout means the callback never runs.
void test_cleanup_disarms_before_deadline() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Gone(): Node {
  const [status, setStatus] = useState<string>("waiting");
  useEffect(() => { const t = setTimeout(() => setStatus("fired"), 100); return () => clearTimeout(t); }, []);
  return (<View><Text>{status}</Text></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Gone")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    expect(session.pending_timers() == 1, "one timer is armed before unmount");
    session.cancel_effects();
    expect(session.pending_timers() == 0, "unmount disarms every timer");
    session.advance(200);
    expect(text_cell(session.state(), "state::status") == "waiting",
           "the cleared timer never fires after unmount");
}

// A dependency change runs the old cleanup, disarms the old timer and arms the new one:
// the old callback never runs.
void test_dep_change_disarms_old_and_arms_new() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Delay(): Node {
  const [wait, setWait] = useState<int>(100);
  const [status, setStatus] = useState<string>("waiting");
  useEffect(() => { const t = setTimeout(() => setStatus("fired"), wait); return () => clearTimeout(t); }, [wait]);
  return (<View><Text>{status}</Text><Button onClick={() => setWait(300)}>Slower</Button></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Delay")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    if (!expect(fixture.button() != 0, "the slower button has an automation id")) {
        return;
    }
    expect(session.pending_timers() == 1, "the first timer is armed");
    const cli::PreviewClickResult click = session.click(fixture.button());
    expect(click.found && int_cell(session.state(), "state::wait") == 300,
           "the click changed the dependency");
    expect(session.pending_timers() == 1, "old disarmed, new armed");
    session.advance(100);
    expect(text_cell(session.state(), "state::status") == "waiting",
           "the old timer's deadline passes with no firing");
    session.advance(199);
    expect(text_cell(session.state(), "state::status") == "waiting", "the new timer is not due");
    session.advance(1);
    expect(text_cell(session.state(), "state::status") == "fired",
           "the new timer fires at its own deadline");
}

// setInterval repeats per period; a period under the 50 ms clamp behaves as 50 ms;
// clearInterval through the stored handle stops it; clearing a fired timeout is a no-op.
void test_interval_repeats_clamps_and_clears() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Ticker(): Node {
  const [ticks, setTicks] = useState<int>(0);
  const bump = () => setTicks((t) => t + 1);
  useEffect(() => { const t = setInterval(bump, 10); const once = setTimeout(() => setTicks(99), 40); clearTimeout(once); return () => clearInterval(t); }, []);
  return (<View><Text>{ticks}</Text></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Ticker")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    expect(session.pending_timers() == 1, "the interval is armed (the cleared timeout is not)");
    session.advance(49);
    expect(int_cell(session.state(), "state::ticks") == 0, "10 ms is clamped to 50 ms");
    session.advance(1);
    expect(int_cell(session.state(), "state::ticks") == 1,
           "the first tick lands at 50 ms, got " +
               std::to_string(int_cell(session.state(), "state::ticks")));
    session.advance(50);
    expect(int_cell(session.state(), "state::ticks") == 2, "the interval repeats");
    session.cancel_effects();
    expect(session.pending_timers() == 0, "cancel disarms the interval");
    session.advance(200);
    expect(int_cell(session.state(), "state::ticks") == 2,
           "no ticks after the interval was cleared (and the cleared timeout never set 99)");
}

// useInterval runs the callback of the latest render, as the native output does, and a render does
// not restart it (docs/specs/state-updates-v1.md section 4).
void test_use_interval_runs_the_latest_callback() {
    constexpr const char* kSource = R"(
import { useState, useInterval } from "tessera";
export function Adder(): Node {
  const [step, setStep] = useState<int>(1);
  const [sum, setSum] = useState<int>(0);
  useInterval(() => setSum(sum + step), 100);
  return (<View><Text>{sum}</Text><Button onClick={() => setStep(step * 10)}>More</Button></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Adder")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    session.advance(100);
    expect(int_cell(session.state(), "state::sum") == 1, "the first tick adds the first step");
    session.advance(60);
    (void)session.click(fixture.button());
    expect(session.pending_timers() == 1, "the click leaves the interval armed");
    session.advance(40);
    expect(int_cell(session.state(), "state::sum") == 11,
           "the tick at 200 ms adds the new step to the latest sum, got " +
               std::to_string(int_cell(session.state(), "state::sum")));
}

// useNow: the cell takes the clock when the effect runs and on every tick; period 0 reads once.
void test_use_now_reads_clock() {
    constexpr const char* kTicking = R"(
import { useState, useEffect, useNow } from "tessera";
export function Clock(): Node {
  const now = useNow(1000);
  const [label, setLabel] = useState<string>("boot");
  useEffect(() => { if (now > 0.0) { setLabel("ticking"); } }, [now]);
  return (<View><Text>{label}</Text></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kTicking, "Clock")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    expect(session.pending_timers() == 1, "useNow(1000) arms its interval");
    session.advance(1000);
    expect(session.pending_timers() == 1, "the interval ticked and re-armed");

    constexpr const char* kOnce = R"(
import { useNow } from "tessera";
export function Once(): Node {
  const now = useNow(0);
  return (<View><Text>{now}</Text></View>);
}
)";
    Fixture once;
    if (!once.build(kOnce, "Once")) {
        return;
    }
    cli::PreviewSession& once_session = *once.session;
    expect(once_session.pending_timers() == 0, "useNow(0) arms nothing");
    const double initial = float_cell(once_session.state(), "state::now");
    expect(std::isfinite(initial), "useNow(0) wrote the clock into its cell at the effect run");
    once_session.advance(5000);
    expect(float_cell(once_session.state(), "state::now") == initial, "useNow(0) never re-reads");
    expect(once_session.pending_timers() == 0, "still nothing armed");
}

// A sync effect without timers runs on build and on dependency change; the cleanup of the
// previous run lands before the new body (React order), pinned by the final write.
void test_sync_effect_body_and_cleanup_order() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Order(): Node {
  const [who, setWho] = useState<string>("nobody");
  const [last, setLast] = useState<string>("boot");
  useEffect(() => { setLast(`run:${who}`); return () => setLast(`cleanup:${who}`); }, [who]);
  return (<View><Text>{last}</Text><Button onClick={() => setWho("Ada")}>Pick Ada</Button></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Order")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    if (!expect(fixture.button() != 0, "the pick button has an automation id")) {
        return;
    }
    expect(text_cell(session.state(), "state::last") == "run:nobody",
           "the mount body ran, got " + text_cell(session.state(), "state::last"));
    expect(session.effect_runs() == 1, "one sync start spent");
    const cli::PreviewClickResult click = session.click(fixture.button());
    expect(click.found && text_cell(session.state(), "state::who") == "Ada",
           "the click changed the dependency");
    // Cleanup-before-body: if the new body ran first, the cleanup's write would be final.
    expect(text_cell(session.state(), "state::last") == "run:Ada",
           "cleanup ran before the new body, got " + text_cell(session.state(), "state::last"));
    expect(session.effect_runs() == 2, "mount plus one dependency change started two runs");
    expect(session.effect_failures().empty(), "no failure is recorded");
}

// A timer callback that exceeds the evaluator budget refuses whole (no partial write) and
// is reported by name, like a dispatch failure.
void test_callback_budget_refuses_whole() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Greedy(): Node {
  const [blob, setBlob] = useState<string>("x");
  const grow = () => { setBlob((b) => b + b); setBlob((b) => b + b); setBlob((b) => b + b); setBlob((b) => b + b); setBlob((b) => b + b); setBlob((b) => b + b); };
  useEffect(() => { const t = setTimeout(grow, 10); return () => clearTimeout(t); }, []);
  return (<View><Text>{blob}</Text></View>);
}
)";
    Fixture fixture;
    cli::PreviewSession::Options options;
    options.budget.max_value_bytes = 64;
    if (!fixture.build(kSource, "Greedy", options)) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    session.advance(10);
    expect(text_cell(session.state(), "state::blob") == "x",
           "the refused callback left no partial write, got " +
               text_cell(session.state(), "state::blob"));
    expect(!session.last_unrun().empty(), "the refused callback is reported unrun by name");
}

// A self-rearming 0-delay timeout chain stops at the firing cap with a named failure, within
// the same advance — it never spins.
void test_self_rearming_chain_hits_the_cap() {
    constexpr const char* kSource = R"(
import { useState, useEffect } from "tessera";
export function Chain(): Node {
  const [n, setN] = useState<int>(0);
  useEffect(() => { const t = setTimeout(() => setN(n + 1), 0); return () => clearTimeout(t); }, [n]);
  return (<View><Text>{n}</Text></View>);
}
)";
    Fixture fixture;
    cli::PreviewSession::Options options;
    options.max_effect_runs = 8;
    if (!fixture.build(kSource, "Chain", options)) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    // The mount body armed a 0-delay timer. Each advance fires it once, the rebuild
    // restarts the effect (deps changed) and arms the next — until the run budget refuses
    // a start. Bounded advances, so the test itself cannot hang either.
    bool spent = false;
    for (int step = 0; step < 32 && !spent; ++step) {
        session.advance(1);
        for (const std::string& failure : session.effect_failures()) {
            spent = spent || failure == "the effect run limit is spent";
        }
    }
    expect(spent, "the self-rearming chain stopped at the cap, by name");
    const std::int64_t settled = int_cell(session.state(), "state::n");
    session.advance(1);
    session.advance(1);
    expect(int_cell(session.state(), "state::n") == settled, "once refused, the chain is dead");
}

// Surface hidden/occluded pause (ADR-104 follow-up 4, #1526): a paused surface holds its
// non-keepAlive timers, a `keepAlive` timer keeps firing, and the overdue one fires once on resume.
constexpr const char* kPauseSource = R"(
import { useState, useEffect } from "tessera";
export function Pause(): Node {
  const [normal, setNormal] = useState<int>(0);
  const [alive, setAlive] = useState<int>(0);
  const tickNormal = () => setNormal((n) => n + 1);
  const tickAlive = () => setAlive((n) => n + 1);
  useEffect(() => {
    const a = setInterval(tickNormal, 100);
    const b = setInterval(tickAlive, 100, { keepAlive: true });
    return () => { clearInterval(a); clearInterval(b); };
  }, []);
  return (<View><Text>{normal}</Text><Text>{alive}</Text></View>);
}
)";

void test_surface_pause_holds_non_keep_alive_timers() {
    Fixture fixture;
    if (!fixture.build(kPauseSource, "Pause")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    expect(session.pending_timers() == 2, "two intervals are armed");
    session.advance(100);
    expect(int_cell(session.state(), "state::normal") == 1 &&
               int_cell(session.state(), "state::alive") == 1,
           "both intervals fire while the surface is visible");
    session.set_surface_paused(true);
    expect(session.surface_paused(), "the session records the paused surface");
    session.advance(100);
    expect(int_cell(session.state(), "state::normal") == 1,
           "a hidden surface holds a timer without keepAlive");
    expect(int_cell(session.state(), "state::alive") == 2, "a keepAlive timer keeps firing");
    session.set_surface_paused(false);
    expect(!session.surface_paused(), "the surface resumed");
    session.advance(0);
    expect(int_cell(session.state(), "state::normal") == 2,
           "the overdue timer fires once on resume");
    expect(int_cell(session.state(), "state::alive") == 2, "the keepAlive timer gained no burst");
}

void test_platform_hidden_life_pauses_and_resumes_timers() {
    Fixture fixture;
    if (!fixture.build(kPauseSource, "Pause")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    cli::PlatformEventDriver driver;
    cli::PlatformEvent home;
    home.kind = cli::PlatformEventKind::Home;
    const cli::PlatformReply background = driver.deliver(session, home);
    expect(background.ok && background.state == cli::AppLife::Background,
           "Home backgrounds the preview app");
    expect(session.surface_paused(), "a backgrounded platform life pauses the surface timers");
    session.advance(100);
    expect(int_cell(session.state(), "state::normal") == 0,
           "non-keepAlive timers do not fire while the platform surface is hidden");
    expect(int_cell(session.state(), "state::alive") == 1,
           "a keepAlive timer still fires while the platform surface is hidden");
    cli::PlatformEvent resume;
    resume.kind = cli::PlatformEventKind::Resume;
    const cli::PlatformReply foreground = driver.deliver(session, resume);
    expect(foreground.ok && foreground.resumed && foreground.state == cli::AppLife::Running,
           "Resume returns the platform surface to running");
    expect(!session.surface_paused(), "the resumed platform surface unpauses the timers");
    session.advance(0);
    expect(int_cell(session.state(), "state::normal") == 1,
           "the overdue timer fires once after the platform resume");
}

// Mixed advance order: async resumes before timers fire (RuntimeLoop: completions, then
// timers). The async run wakes and writes; the timer callback then appends to that write,
// so the final value pins the sequence.
void test_mixed_advance_order_async_then_timers() {
    constexpr const char* kSource = R"(
import { useState, useEffect, useAsyncEffect } from "tessera";
export function Mixed(): Node {
  const [step, setStep] = useState<string>("start");
  const [armed, setArmed] = useState<bool>(true);
  useAsyncEffect(async () => { await sleep(100); setStep("async"); }, []);
  useEffect(() => { const t = setTimeout(() => setStep(`${step}+timer`), armed ? 100 : 200); return () => clearTimeout(t); }, [armed, step]);
  return (<View><Text>{step}</Text></View>);
}
)";
    Fixture fixture;
    if (!fixture.build(kSource, "Mixed")) {
        return;
    }
    cli::PreviewSession& session = *fixture.session;
    expect(session.pending_tasks() == 1 && session.pending_timers() == 1,
           "one async run sleeps and one timer is armed");
    session.advance(100);
    expect(session.pending_tasks() == 0, "the async run finished");
    expect(text_cell(session.state(), "state::step") == "async+timer",
           "the timer fired after the async resume, got " +
               text_cell(session.state(), "state::step"));
    expect(session.effect_failures().empty(), "no failure is recorded");
}

} // namespace

int main() {
    test_timeout_fires_at_deadline();
    test_cleanup_disarms_before_deadline();
    test_dep_change_disarms_old_and_arms_new();
    test_interval_repeats_clamps_and_clears();
    test_use_interval_runs_the_latest_callback();
    test_use_now_reads_clock();
    test_sync_effect_body_and_cleanup_order();
    test_callback_budget_refuses_whole();
    test_self_rearming_chain_hits_the_cap();
    test_surface_pause_holds_non_keep_alive_timers();
    test_platform_hidden_life_pauses_and_resumes_timers();
    test_mixed_advance_order_async_then_timers();
    if (failures != 0) {
        tessera::testing::err() << "scene_effect_timers: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_effect_timers: ok\n";
    return 0;
}
