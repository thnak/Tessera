// SPDX-License-Identifier: MIT
//
// The built-in services of a window's device group (ADR-104 follow-ups 3, issues #1611 and
// #1524): the group provides a `TimerHost` on its own clock and timer queue (anchored to the Unix
// epoch once) and an `AsyncEffectHost` on its own completion queue, so a component that uses
// `useNow`, a timer effect or an async effect mounts with `group.services()` (or a scope whose
// parent it is) and needs no host wiring. Async effect failures route to the diagnostics logger
// and counter by default, and the sink seam can replace that route. Runs on the null backend.

#include "tessera/app/idle_policy.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/appfw/async_effect_host.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;
using tessera::appfw::AsyncEffectHost;
using tessera::appfw::AsyncEffectSlot;
using tessera::appfw::TimerHost;
using tessera::diagnostics::LogCategory;
using tessera::diagnostics::Logger;
using tessera::diagnostics::LogLevel;
using tessera::diagnostics::MemoryLogSink;
using tessera::diagnostics::MetricsRegistry;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

tessera::runtime::Task<void> mark_started(tessera::runtime::TaskContext, int& ran) {
    ran = 1;
    co_return;
}

std::uint64_t metric_value(const MetricsRegistry& metrics, std::string_view name) {
    for (const tessera::diagnostics::MetricSample& sample : metrics.snapshot()) {
        if (sample.name == name) {
            return sample.value;
        }
    }
    return 0;
}

struct CapturedFailure {
    std::string effect;
    std::string message;
};

void capture_failure(void* context, std::string_view effect, std::string_view message) {
    auto* captured = static_cast<CapturedFailure*>(context);
    captured->effect.assign(effect);
    captured->message.assign(message);
}

} // namespace

int main() {
    Logger logger;
    MemoryLogSink sink;
    logger.add_sink(sink);
    MetricsRegistry metrics;

    WindowDeviceOptions options;
    options.backend = tessera::rendering::rhi::Backend::Null;
    options.logger = &logger;
    options.metrics = &metrics;
    WindowDevice group(options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_services: skipped (no null device)\n";
        return 0;
    }
    const tessera::appfw::ServiceContext& services = group.services();
    expect(services.find<TimerHost>() == &group.timer_host(), "the group provides its TimerHost");
    expect(group.timer_host().platform() == group.platform(),
           "the TimerHost service is bound to the group's platform");
    expect(group.timer_host().epoch_offset_ms() != 0.0, "anchored to the Unix epoch at startup");
    expect(services.find<AsyncEffectHost>() == &group.async_effect_host(),
           "the group provides its AsyncEffectHost");

    // A child scope (the app's own services) resolves both built-ins through its parent.
    tessera::appfw::ServiceContext app_scope(4, &services);
    expect(app_scope.freeze().has_value(), "the app scope freezes");
    expect(app_scope.find<TimerHost>() == &group.timer_host(),
           "an app scope parented on the group resolves the timer host");
    expect(app_scope.find<AsyncEffectHost>() == &group.async_effect_host(),
           "an app scope parented on the group resolves the async effect host");

    expect(!group.ensure_nv12_pipeline(), "no NV12 program before a presentation exists");

    // Idle: nothing armed, so the group parks for the clamp, not a timer.
    expect(group.next_wait_seconds() >= tessera::app::kMaxIdleWaitSeconds - 1e-9,
           "with no timer armed the group schedules no wake");
    tessera::appfw::TimerSlot slot;
    expect(group.timer_host().arm_interval(slot, 100.0, [] {}), "a tick arms");
    expect(group.next_wait_seconds() <= 0.1 + 1e-6, "the armed tick is the next wake");
    group.timer_host().disarm(slot);
    expect(group.next_wait_seconds() >= tessera::app::kMaxIdleWaitSeconds - 1e-9,
           "disarmed, the group idles again");

    // An async effect run starts nothing inline; the group loop's tick drains the queue.
    AsyncEffectSlot effect;
    int ran = 0;
    expect(
        group.async_effect_host().spawn(mark_started(group.async_effect_host().begin(effect), ran)),
        "an async effect run spawns on the group host");
    expect(ran == 0, "nothing runs inline: the first step is posted to the group queue");
    (void)group.loop().tick();
    expect(ran == 1, "the group loop drains the async effect completion queue");

    // A host that attached another loop queue still drains the group's async queue per tick.
    {
        tessera::runtime::CompletionQueue attached(16);
        group.loop().set_completion_queue(&attached);
        AsyncEffectSlot second;
        int second_ran = 0;
        expect(group.async_effect_host().spawn(
                   mark_started(group.async_effect_host().begin(second), second_ran)),
               "a second run spawns while another queue is attached");
        (void)group.pump_windows_once();
        expect(second_ran == 1, "pump_windows_once drains the group's own async queue too");
        group.loop().set_completion_queue(nullptr);
    }

    // Default failure routing (ADR-025 diagnostics): a Logger record in the Async category and
    // the counter increment, with no exception escaping the host.
    group.async_effect_host().report_failure("demo::Load", "service failed");
    expect(group.async_effect_host().failures() == 1, "the host counted the failure");
    expect(!sink.records().empty(), "the default sink logged the failure");
    if (!sink.records().empty()) {
        const tessera::diagnostics::LogRecord& record = sink.records().back();
        expect(record.level == LogLevel::Error && record.category == LogCategory::Async,
               "the record is an Error in the Async category");
        expect(record.message.find("demo::Load") != std::string::npos &&
                   record.message.find("service failed") != std::string::npos,
               "the record names the effect and the message");
    }
    expect(metric_value(metrics, "async.effect.failures") == 1,
           "the async.effect.failures counter recorded the failure");

    // The sink is replaceable, which is how an app root routes host failures to its boundary.
    CapturedFailure captured;
    group.async_effect_host().set_failure_sink(&capture_failure, &captured);
    group.async_effect_host().report_failure("demo::Other", "boundary route");
    expect(captured.effect == "demo::Other" && captured.message == "boundary route",
           "an installed sink receives the effect and message");
    expect(metric_value(metrics, "async.effect.failures") == 1,
           "replacing the sink replaces the default diagnostics route");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "app_window_services tests passed\n";
    return 0;
}
