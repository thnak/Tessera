// SPDX-License-Identifier: MIT

// The async-effect failure route (issue #1524, docs/specs/error-boundaries-v1.md section 6): an
// uncaught `AsyncEffectHost` failure becomes an `Async` boundary report. The route's sink is the
// host's `FailureSink` unchanged, so a root installs it with one `set_failure_sink` call; the
// owning boundary shows its fallback and calls onError, a bounded message is truncated, and a
// removed boundary drops the report instead of resurrecting a dead subtree.

#include "boundary_test_support.hpp"
#include "tessera/appfw/async_effect_host.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/boundary/async_effect_route.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

using tessera::appfw::AsyncEffectHost;
using tessera::appfw::TaskScope;
using tessera::runtime::CompletionQueue;
using tessera::runtime::ManualClock;
using tessera::runtime::TimerQueue;
using tessera::ui::boundary::AsyncEffectFailureRoute;
using tessera::ui::boundary::BoundaryCode;
using tessera::ui::boundary::BoundaryConfig;
using tessera::ui::boundary::BoundaryId;
using tessera::ui::boundary::BoundaryPhase;
using tessera::ui::boundary::BoundaryTable;
using tessera::ui::boundary::kMaxMessageBytes;
using tessera::ui::boundary::MemoryReportSink;
using tessera::ui::boundary::test::RecordingOwner;
using tessera::ui::boundary::test::RecordingRoot;
using tessera::ui::boundary::test::RecordingSink;

// A root installs the route on the host's sink with no adapter: the noexcept sink converts to the
// host's plain `FailureSink` pointer.
static_assert(
    std::is_convertible_v<decltype(&AsyncEffectFailureRoute::sink), AsyncEffectHost::FailureSink>,
    "the route's sink installs on the host's FailureSink");

struct Rig {
    ManualClock clock{0.0};
    TimerQueue timers{8};
    CompletionQueue completions{64};
    TaskScope scope{clock, completions};
    AsyncEffectHost host{scope, clock, timers, completions};
};

BoundaryConfig make_config() {
    BoundaryConfig config;
    config.component = "dashboard.panel";
    config.subtree = "subtree::panel";
    config.fallback = "subtree::panel.fallback";
    return config;
}

void test_uncaught_failure_shows_the_fallback() {
    RecordingRoot root;
    MemoryReportSink diagnostics;
    BoundaryTable table(root, diagnostics);
    RecordingOwner owner;
    RecordingSink panel;
    const auto id = table.add(make_config(), &panel, &owner);
    check(id.has_value(), "the boundary registers");
    if (!id) {
        return;
    }
    const BoundaryId boundary = *id;

    Rig rig;
    AsyncEffectFailureRoute route(table, boundary);
    rig.host.set_failure_sink(&AsyncEffectFailureRoute::sink, &route);

    rig.host.report_failure("demo::Load", "network down");

    const auto* state = table.state(boundary);
    check(state != nullptr && state->phase == BoundaryPhase::Fallback,
          "the owning boundary shows its fallback");
    check(owner.count("subtree::panel") == 1, "the failed child subtree is detached once");
    check(rig.host.failures() == 1, "the host still counts the failure");
    check(panel.reports.size() == 1, "onError receives exactly one report");
    if (panel.last() != nullptr) {
        check(panel.last()->code == BoundaryCode::Async, "it is an async report");
        check(panel.last()->boundary == boundary, "it names the owning boundary");
        check(panel.last()->error.code == "async_effect", "the report code names the source");
        check(panel.last()->error.message.find("demo::Load") != std::string::npos &&
                  panel.last()->error.message.find("network down") != std::string::npos,
              "the failing effect and its text reach onError");
    }
    check(diagnostics.count(BoundaryCode::Async) == 0,
          "a live boundary's report is not a diagnostics-era drop");
}

void test_a_long_failure_is_bounded() {
    RecordingRoot root;
    MemoryReportSink diagnostics;
    BoundaryTable table(root, diagnostics);
    RecordingSink panel;
    const auto id = table.add(make_config(), &panel, nullptr);
    check(id.has_value(), "the boundary registers");
    if (!id) {
        return;
    }

    Rig rig;
    AsyncEffectFailureRoute route(table, *id);
    rig.host.set_failure_sink(&AsyncEffectFailureRoute::sink, &route);
    rig.host.report_failure(std::string(200, 'e'), std::string(2000, 'x'));

    check(panel.last() != nullptr && panel.last()->error.message.size() <= kMaxMessageBytes,
          "a long effect text is bounded like every other boundary message");
}

void test_a_removed_boundary_drops_the_report() {
    RecordingRoot root;
    MemoryReportSink diagnostics;
    BoundaryTable table(root, diagnostics);
    RecordingSink panel;
    const auto id = table.add(make_config(), &panel, nullptr);
    check(id.has_value(), "the boundary registers");
    if (!id) {
        return;
    }

    Rig rig;
    AsyncEffectFailureRoute route(table, *id);
    rig.host.set_failure_sink(&AsyncEffectFailureRoute::sink, &route);
    check(table.remove(*id) == 1, "the boundary unmounts");

    rig.host.report_failure("demo::Load", "too late");

    check(panel.reports.empty(), "a removed boundary's onError is not called");
    check(diagnostics.count(BoundaryCode::Async) == 1,
          "the late report reaches diagnostics as a drop");
    check(diagnostics.reports().back().dropped, "the diagnostics record is marked dropped");
}

void test_retargeting_and_a_null_context_are_safe() {
    RecordingRoot root;
    MemoryReportSink diagnostics;
    BoundaryTable table(root, diagnostics);
    RecordingSink first;
    RecordingSink second;
    const auto a = table.add(make_config(), &first, nullptr);
    BoundaryConfig other = make_config();
    other.component = "dashboard.other";
    const auto b = table.add(other, &second, nullptr);
    check(a.has_value() && b.has_value(), "two boundaries register");
    if (!a || !b) {
        return;
    }

    Rig rig;
    AsyncEffectFailureRoute route(table, *a);
    check(route.owner() == *a, "the route starts on its owner");
    route.set_owner(*b);
    route.set_now(2.5);
    check(route.owner() == *b, "the route can be retargeted");
    rig.host.set_failure_sink(&AsyncEffectFailureRoute::sink, &route);
    rig.host.report_failure("demo::Other", "boom");
    check(first.reports.empty() && second.reports.size() == 1,
          "the report follows the retargeted owner");
    AsyncEffectFailureRoute::sink(nullptr, "demo::Ignored", "no context");
}

} // namespace

int main() {
    test_uncaught_failure_shows_the_fallback();
    test_a_long_failure_is_bounded();
    test_a_removed_boundary_drops_the_report();
    test_retargeting_and_a_null_context_are_safe();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "async effect route tests passed\n";
    return 0;
}
