// SPDX-License-Identifier: MIT
//
// UI-thread watchdog (issue #1859, ADR-147 decision 4). Deterministic under ManualClock: a fault
// source injects exact page-fault counts, a stack source injects exact frames, and the report sink
// captures the structured report so the assertions never read the wall clock or the host's real
// page-fault counters.

#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/diagnostics/ui_thread_watchdog.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::diagnostics::LogCategory;
using tessera::diagnostics::Logger;
using tessera::diagnostics::LogLevel;
using tessera::diagnostics::MemoryLogSink;
using tessera::diagnostics::MetricsRegistry;
using tessera::diagnostics::ProcessPageFaults;
using tessera::diagnostics::TraceRecorder;
using tessera::diagnostics::UiThreadStallReport;
using tessera::diagnostics::UiThreadWatchdog;
using tessera::runtime::ManualClock;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "ui_thread_watchdog: " << message << "\n";
    }
    return condition;
}

std::uint64_t metric_value(const MetricsRegistry& registry, std::string_view name) {
    for (std::size_t id = 0; id < registry.size(); ++id) {
        if (registry.name(id) == name) {
            return registry.value(id);
        }
    }
    return std::numeric_limits<std::uint64_t>::max();
}

struct FaultState {
    ProcessPageFaults values{};
};

bool fault_source(void* context, ProcessPageFaults& out) {
    const FaultState& state = *static_cast<const FaultState*>(context);
    out = state.values;
    return out.valid;
}

struct StackState {
    std::size_t calls = 0;
    std::uint32_t count = 0;
    std::uintptr_t value = 0;
};

std::size_t stack_source(void* context, std::uintptr_t* frames, std::size_t capacity) {
    StackState& state = *static_cast<StackState*>(context);
    ++state.calls;
    const std::size_t count = std::min<std::size_t>(state.count, capacity);
    for (std::size_t index = 0; index < count; ++index) {
        frames[index] = state.value + index;
    }
    return count;
}

struct ReportCapture {
    std::vector<UiThreadStallReport> reports;
};

void report_sink(void* context, const UiThreadStallReport& report) {
    static_cast<ReportCapture*>(context)->reports.push_back(report);
}

bool near(double actual, double expected) {
    return std::fabs(actual - expected) <= 1.0e-9;
}

bool check_stall_report() {
    ManualClock clock;
    MetricsRegistry metrics;
    Logger logger;
    MemoryLogSink log_sink;
    logger.add_sink(log_sink);
    TraceRecorder trace(32, &clock, true);
    UiThreadWatchdog::Config config;
    config.stall_threshold_seconds = 0.5;
    UiThreadWatchdog watchdog(clock, config);
    FaultState faults;
    StackState stack{0, 3, 0x1000};
    ReportCapture capture;
    watchdog.set_page_fault_source(fault_source, &faults);
    watchdog.set_stack_source(stack_source, &stack);
    watchdog.set_report_sink(report_sink, &capture);
    watchdog.set_diagnostics(&logger, &metrics, &trace);

    bool ok = expect(metrics.size() == 4, "four app.ui_thread metrics are registered");
    // Tick 1: baseline. Tick 2: healthy. Neither samples a reporting stack or emits a record.
    faults.values = {100, 2, true};
    watchdog.begin_tick();
    clock.advance(0.1);
    ok = expect(!watchdog.end_tick(), "first short tick is healthy") && ok;
    faults.values = {130, 3, true};
    watchdog.begin_tick();
    clock.advance(0.25);
    ok = expect(!watchdog.end_tick(), "second short tick is healthy") && ok;
    ok = expect(capture.reports.empty(), "healthy ticks emit no stall report") &&
         expect(log_sink.records().empty(), "healthy ticks log nothing") && ok;
    ok = expect(stack.calls == 0, "healthy ticks do not capture a stack") && ok;

    // Tick 3: the counters advance across the tick, so the report carries the delta, not the total.
    faults.values = {900, 7, true};
    watchdog.begin_tick();
    clock.advance(1.0);
    faults.values = {1670, 12, true};
    const bool reported = watchdog.end_tick();
    ok =
        expect(reported, "a stalled tick returns true and reports") &&
        expect(capture.reports.size() == 1, "one stall report is captured") &&
        expect(near(capture.reports[0].stall_seconds, 1.0), "stall duration is recorded") &&
        expect(near(capture.reports[0].threshold_seconds, 0.5), "threshold is recorded") &&
        expect(capture.reports[0].beat == 3, "beat number is recorded") &&
        expect(capture.reports[0].page_fault_delta == 770, "page-fault delta is recorded") &&
        expect(capture.reports[0].major_page_fault_delta == 5, "major-fault delta is recorded") &&
        expect(capture.reports[0].page_faults == 1670 && capture.reports[0].major_page_faults == 12,
               "end fault counters are recorded") &&
        expect(capture.reports[0].page_faults_valid, "valid samples mark the delta valid") &&
        expect(capture.reports[0].stack_frames == 3, "stack frames are captured") &&
        expect(capture.reports[0].stack[0] == 0x1000 && capture.reports[0].stack[2] == 0x1002,
               "stack frame values are recorded") &&
        ok;
    ok = expect(stack.calls == 1, "the stack is captured once for the report") &&
         expect(log_sink.records().size() == 1, "one warning is logged") &&
         expect(log_sink.records()[0].level == LogLevel::Warn &&
                    log_sink.records()[0].category == LogCategory::App &&
                    log_sink.records()[0].tick == 3,
                "the warning carries level, category and beat") &&
         expect(log_sink.records()[0].message.find("page-fault delta 770") != std::string::npos &&
                    log_sink.records()[0].message.find("major 5") != std::string::npos &&
                    log_sink.records()[0].message.find("stack frames 3") != std::string::npos,
                "the warning carries the page-fault delta and stack count") &&
         ok;
    ok = expect(metric_value(metrics, "app.ui_thread.stalls") == 1 &&
                    metric_value(metrics, "app.ui_thread.beats") == 3 &&
                    metric_value(metrics, "app.ui_thread.last_stall_ms") == 1000 &&
                    metric_value(metrics, "app.ui_thread.last_page_fault_delta") == 770,
                "the app.ui_thread metrics carry the stall and deltas") &&
         ok;
    ok = expect(watchdog.stats().beats == 3 && watchdog.stats().stalls == 1 &&
                    near(watchdog.stats().last_stall_seconds, 1.0) &&
                    watchdog.stats().last_page_fault_delta == 770,
                "stats match the report") &&
         ok;
#if defined(TESSERA_ENABLE_TRACING)
    bool traced = false;
    for (const auto& event : trace.events()) {
        if (event.name == "ui_thread_stall" && event.tick == 3) {
            traced = true;
        }
    }
    ok = expect(traced, "the stall writes the ui_thread_stall trace marker") && ok;
#else
    (void)trace;
#endif
    return ok;
}

bool check_episode_latch_and_tick_scope() {
    ManualClock clock;
    UiThreadWatchdog watchdog(clock);
    FaultState faults;
    ReportCapture capture;
    watchdog.set_page_fault_source(fault_source, &faults);
    watchdog.set_report_sink(report_sink, &capture);

    bool ok = true;
    faults.values = {1000, 10, true};
    {
        const UiThreadWatchdog::TickScope scope(watchdog);
        clock.advance(0.2);
    }
    ok = expect(watchdog.stats().beats == 1 && watchdog.stats().stalls == 0,
                "TickScope closes a healthy tick") &&
         ok;

    // One slow tick reports once; a second slow tick is the same episode and stays silent.
    faults.values = {1200, 10, true};
    {
        const UiThreadWatchdog::TickScope scope(watchdog);
        clock.advance(0.8);
        faults.values = {1500, 13, true};
    }
    ok = expect(capture.reports.size() == 1 && capture.reports[0].page_fault_delta == 300 &&
                    capture.reports[0].major_page_fault_delta == 3,
                "the first slow tick reports its page-fault delta") &&
         ok;
    faults.values = {1600, 13, true};
    watchdog.begin_tick();
    clock.advance(0.9);
    faults.values = {1700, 13, true};
    ok = expect(!watchdog.end_tick(), "a continued slow tick does not report again") &&
         expect(capture.reports.size() == 1, "one report per stall episode") &&
         expect(watchdog.stats().stalls == 1, "the stall counter counts episodes") && ok;

    // A healthy tick ends the episode, so the next stall reports again.
    faults.values = {1710, 13, true};
    watchdog.begin_tick();
    clock.advance(0.1);
    ok = expect(!watchdog.end_tick(), "the healthy tick clears the episode") && ok;
    faults.values = {1800, 13, true};
    watchdog.begin_tick();
    clock.advance(0.75);
    faults.values = {2000, 14, true};
    ok = expect(watchdog.end_tick(), "a new stall after a healthy tick reports") &&
         expect(capture.reports.size() == 2 && capture.reports[1].page_fault_delta == 200 &&
                    capture.reports[1].major_page_fault_delta == 1,
                "the second episode reports its own delta") &&
         expect(watchdog.stats().beats == 5 && watchdog.stats().stalls == 2,
                "beats and stalls count the episode ticks") &&
         ok;
    return ok;
}

bool check_invalid_faults_and_disabled_stack() {
    ManualClock clock;
    UiThreadWatchdog::Config config;
    config.capture_stack = false;
    UiThreadWatchdog watchdog(clock, config);
    FaultState faults;
    faults.values = {0, 0, false};
    StackState stack{0, 5, 0x2000};
    ReportCapture capture;
    watchdog.set_page_fault_source(fault_source, &faults);
    watchdog.set_stack_source(stack_source, &stack);
    watchdog.set_report_sink(report_sink, &capture);

    // An invalid sample is still a stall report, but it never claims a measured delta or stack.
    watchdog.begin_tick();
    clock.advance(0.75);
    const bool reported = watchdog.end_tick();
    bool ok =
        expect(reported, "a stall reports even without page-fault counters") &&
        expect(capture.reports.size() == 1, "the report is captured") &&
        expect(!capture.reports[0].page_faults_valid, "invalid samples mark the delta invalid") &&
        expect(capture.reports[0].page_fault_delta == 0 &&
                   capture.reports[0].major_page_fault_delta == 0,
               "invalid samples produce zero deltas") &&
        expect(capture.reports[0].stack_frames == 0 && stack.calls == 0,
               "capture_stack=false skips stack capture");
    return ok;
}

bool check_nested_tick_scope() {
    ManualClock clock;
    UiThreadWatchdog watchdog(clock);
    FaultState faults;
    ReportCapture capture;
    watchdog.set_page_fault_source(fault_source, &faults);
    watchdog.set_report_sink(report_sink, &capture);
    bool ok = true;
    faults.values = {100, 0, true};
    {
        const UiThreadWatchdog::TickScope outer(watchdog);
        clock.advance(0.4);
        {
            const UiThreadWatchdog::TickScope inner(watchdog);
            clock.advance(0.15);
        }
        ok = expect(watchdog.stats().beats == 0,
                    "a nested scope does not close or count the outer tick") &&
             ok;
        clock.advance(0.1);
    }
    ok = expect(capture.reports.size() == 1, "the outer scope reports the stalled tick") &&
         expect(near(capture.reports[0].stall_seconds, 0.65),
                "the stall sample includes nested work instead of restarting") &&
         expect(watchdog.stats().beats == 1, "the outer scope counts one beat") && ok;

    faults.values = {150, 0, true};
    {
        const UiThreadWatchdog::TickScope outer(watchdog);
        clock.advance(0.1);
        {
            const UiThreadWatchdog::TickScope inner(watchdog);
            clock.advance(0.1);
        }
    }
    ok = expect(watchdog.stats().beats == 2 && capture.reports.size() == 1,
                "a nested scope in a healthy tick adds no beat or report") &&
         ok;
    return ok;
}

bool check_custom_threshold() {
    ManualClock clock;
    UiThreadWatchdog::Config config;
    config.stall_threshold_seconds = 0.25;
    UiThreadWatchdog watchdog(clock, config);
    FaultState faults;
    ReportCapture capture;
    watchdog.set_page_fault_source(fault_source, &faults);
    watchdog.set_report_sink(report_sink, &capture);

    bool ok = true;
    faults.values = {10, 0, true};
    watchdog.begin_tick();
    clock.advance(0.2);
    ok = expect(!watchdog.end_tick(), "a tick under the configured threshold is healthy") && ok;
    watchdog.begin_tick();
    clock.advance(0.3);
    const bool reported = watchdog.end_tick();
    ok = expect(reported, "a tick over the configured threshold stalls") &&
         expect(capture.reports.size() == 1 && near(capture.reports[0].threshold_seconds, 0.25) &&
                    near(capture.reports[0].stall_seconds, 0.3),
                "the report carries the configured threshold and the measured stall") &&
         ok;
    return ok;
}

bool check_config_and_unpaired_calls() {
    ManualClock clock;
    UiThreadWatchdog::Config invalid;
    invalid.stall_threshold_seconds = std::numeric_limits<double>::quiet_NaN();
    UiThreadWatchdog watchdog(clock, invalid);
    bool ok = expect(near(watchdog.config().stall_threshold_seconds, 0.5),
                     "an invalid threshold falls back to the default") &&
              expect(!watchdog.end_tick(), "end_tick without begin_tick is a no-op") &&
              expect(watchdog.stats().beats == 0, "an unpaired end does not count a beat");
    watchdog.reset();
    ok = expect(watchdog.stats().beats == 0 && watchdog.stats().stalls == 0,
                "reset clears the stats") &&
         ok;
    const ProcessPageFaults sampled = tessera::diagnostics::sample_process_page_faults();
    ok = expect(!sampled.valid || sampled.total >= sampled.major,
                "the native sample is internally consistent") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = check_stall_report() && ok;
    ok = check_episode_latch_and_tick_scope() && ok;
    ok = check_invalid_faults_and_disabled_stack() && ok;
    ok = check_nested_tick_scope() && ok;
    ok = check_custom_threshold() && ok;
    ok = check_config_and_unpaired_calls() && ok;
    if (!ok) {
        tessera::testing::err() << "ui_thread_watchdog: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "ui_thread_watchdog: ok\n";
    return 0;
}
