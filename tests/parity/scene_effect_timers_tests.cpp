// SPDX-License-Identifier: MIT
//
// Sync effects and timers in the preview session (ADR-104, issue #1526): a `useEffect` body
// runs whole at build and on dependency change (cleanup first), and its
// `setTimeout`/`setInterval`/`useNow` arm the session's `ManualClock` stack, fired only by
// `advance()`. The same TSX runs in native builds through `TimerHost`; here the session is
// the loop. Deterministic: session time is a counter the test advances by hand.

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_effect_timers: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::string analyze_error(std::string_view text) {
    namespace jsx = tessera::compiler::jsx;
    namespace rules = tessera::compiler::rules;
    auto parsed = jsx::parse_module(text);
    if (!parsed.ok()) {
        return "parse";
    }
    jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            return std::string(diagnostic.code) + ": " + diagnostic.message;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
        return std::string(diagnostic.code) + ": " + diagnostic.message;
    }
    return "no analyzed diagnostics (lowering?)";
}

// One evaluated source and the session built on it, in that lifetime order (the scene
// borrows the IR's strings, so the evaluation must outlive the session).
struct Fixture {
    std::optional<cli::EvaluatedScene> scene;
    std::optional<cli::PreviewSession> session;

    bool build(std::string_view source, std::string_view component,
               cli::PreviewSession::Options options = {}) {
        cli::ScenePreviewOptions preview;
        preview.file = "ui/Preview.tsx";
        preview.salt = "preview";
        auto evaluated = cli::evaluate_source(source, preview.file, preview.salt, component);
        if (!evaluated) {
            expect(false, "the source evaluates: " + analyze_error(source));
            return false;
        }
        scene = std::move(*evaluated);
        const ui::style::CompiledStyleSheet sheet = ui::style::compile_stylesheet(
            "View { display: flex; flex-direction: column; }\n"
            "Text { display: block; height: 24px; font-size: 16px; }\n"
            "Button { width: 120px; height: 32px; }\n");
        session.emplace(scene->module, scene->selected(), sheet, std::move(options));
        return expect(session->built(), "the scene builds: " + std::string(session->build_error()));
    }

    [[nodiscard]] std::uint64_t button(std::uint64_t ordinal = 0) const {
        struct Walk {
            static std::uint64_t find(const tessera::compiler::ir::Node& node,
                                      std::uint64_t& left) {
                if (node.kind == tessera::compiler::ir::NodeKind::Button &&
                    !node.automation_id.empty()) {
                    if (left == 0) {
                        return std::stoull(node.automation_id);
                    }
                    --left;
                }
                for (const auto& child : node.children) {
                    if (const std::uint64_t found = find(child, left); found != 0) {
                        return found;
                    }
                }
                return 0;
            }
        };
        std::uint64_t left = ordinal;
        return Walk::find(scene->selected().root, left);
    }
};

std::string text_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name == name) {
            if (const std::string* value = std::get_if<std::string>(&cell.value)) {
                return *value;
            }
            return "(not a string)";
        }
    }
    return "(missing)";
}

std::int64_t int_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name == name) {
            if (const int* value = std::get_if<int>(&cell.value)) {
                return *value;
            }
            return -999999;
        }
    }
    return -999999;
}

double float_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name == name) {
            if (const double* value = std::get_if<double>(&cell.value)) {
                return *value;
            }
            if (const int* value = std::get_if<int>(&cell.value)) {
                return static_cast<double>(*value);
            }
            return -1.0;
        }
    }
    return -1.0;
}

std::string painted_texts(const ui::Node& node) {
    std::string out;
    const auto& paint = node.paint_data();
    if (paint.has_value()) {
        out += paint->text;
    }
    for (const auto& child : node.children()) {
        out += painted_texts(*child);
    }
    return out;
}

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
  const bump = () => setTicks(ticks + 1);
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
  const grow = () => { setBlob(blob + blob); setBlob(blob + blob); setBlob(blob + blob); setBlob(blob + blob); setBlob(blob + blob); setBlob(blob + blob); };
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
    test_use_now_reads_clock();
    test_sync_effect_body_and_cleanup_order();
    test_callback_budget_refuses_whole();
    test_self_rearming_chain_hits_the_cap();
    test_mixed_advance_order_async_then_timers();
    if (failures != 0) {
        tessera::testing::err() << "scene_effect_timers: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_effect_timers: ok\n";
    return 0;
}
