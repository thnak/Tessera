// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/diagnostics/ui_thread_watchdog.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// psapi.h must follow windows.h.
#include <psapi.h>
#elif !defined(__EMSCRIPTEN__)
#include <sys/resource.h>
#if !defined(__ANDROID__)
#include <execinfo.h>
#endif
#endif

namespace tessera::diagnostics {
namespace {

constexpr double kDefaultStallThresholdSeconds = 0.5;

std::uint64_t milliseconds_of(double seconds) noexcept {
    if (!std::isfinite(seconds) || seconds <= 0.0) {
        return 0;
    }
    const double milliseconds = seconds * 1000.0;
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::uint64_t>::max());
    if (milliseconds >= kMax) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return static_cast<std::uint64_t>(milliseconds + 0.5);
}

std::size_t native_stack_capture(std::uintptr_t* frames, std::size_t capacity) noexcept {
// Bionic has backtrace() only from API 33, above the level Android builds target.
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
    (void)frames;
    (void)capacity;
    return 0;
#else
    void* raw[kUiThreadWatchdogStackFrames] = {};
    const std::size_t limit = std::min(capacity, kUiThreadWatchdogStackFrames);
    int captured = 0;
#if defined(_WIN32)
    captured =
        static_cast<int>(::RtlCaptureStackBackTrace(1, static_cast<DWORD>(limit), raw, nullptr));
#else
    captured = ::backtrace(raw, static_cast<int>(limit));
#endif
    if (captured <= 0) {
        return 0;
    }
    const std::size_t count = std::min(static_cast<std::size_t>(captured), limit);
    for (std::size_t index = 0; index < count; ++index) {
        frames[index] = reinterpret_cast<std::uintptr_t>(raw[index]);
    }
    return count;
#endif
}

} // namespace

ProcessPageFaults sample_process_page_faults() noexcept {
    ProcessPageFaults out;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0) {
        out.total = counters.PageFaultCount;
        out.major = 0; // Windows exposes only the combined fault count here.
        out.valid = true;
    }
#elif defined(__EMSCRIPTEN__)
    // The browser gives no page-fault counters.
    (void)out;
#else
    rusage usage{};
    if (::getrusage(RUSAGE_SELF, &usage) == 0 && usage.ru_minflt >= 0 && usage.ru_majflt >= 0) {
        out.major = static_cast<std::uint64_t>(usage.ru_majflt);
        out.total = static_cast<std::uint64_t>(usage.ru_minflt) + out.major;
        out.valid = true;
    }
#endif
    return out;
}

UiThreadWatchdog::UiThreadWatchdog(runtime::Clock& clock) noexcept
    : UiThreadWatchdog(clock, Config{}) {}

UiThreadWatchdog::UiThreadWatchdog(runtime::Clock& clock, Config config) noexcept
    : clock_(&clock),
      config_(config) {
    if (!std::isfinite(config_.stall_threshold_seconds) || config_.stall_threshold_seconds <= 0.0) {
        config_.stall_threshold_seconds = kDefaultStallThresholdSeconds;
    }
}

void UiThreadWatchdog::begin_tick() noexcept {
    tick_start_seconds_ = clock_->now_seconds();
    sample_page_faults(tick_start_faults_);
    active_ = true;
}

bool UiThreadWatchdog::end_tick() noexcept {
    if (!active_) {
        return false;
    }
    active_ = false;
    ++stats_.beats;
    if (metrics_ != nullptr) {
        metrics_->increment(beats_metric_);
    }
    const double elapsed = clock_->now_seconds() - tick_start_seconds_;
    // Written as a negated comparison so a non-finite elapsed value is treated as healthy rather
    // than reported as a stall.
    if (!(elapsed > config_.stall_threshold_seconds)) {
        in_stall_ = false;
        return false;
    }
    if (in_stall_) {
        return false;
    }
    in_stall_ = true;
    ++stats_.stalls;

    ProcessPageFaults end_faults;
    sample_page_faults(end_faults);
    UiThreadStallReport report;
    report.stall_seconds = elapsed;
    report.threshold_seconds = config_.stall_threshold_seconds;
    report.beat = stats_.beats;
    if (end_faults.valid) {
        report.page_faults = end_faults.total;
        report.major_page_faults = end_faults.major;
    }
    if (tick_start_faults_.valid && end_faults.valid &&
        end_faults.total >= tick_start_faults_.total &&
        end_faults.major >= tick_start_faults_.major) {
        report.page_fault_delta = end_faults.total - tick_start_faults_.total;
        report.major_page_fault_delta = end_faults.major - tick_start_faults_.major;
        report.page_faults_valid = true;
    }
    stats_.last_stall_seconds = elapsed;
    stats_.last_page_fault_delta = report.page_fault_delta;
    if (config_.capture_stack) {
        capture_stack(report);
    }
    publish(report);
    return true;
}

void UiThreadWatchdog::set_diagnostics(Logger* logger, MetricsRegistry* metrics,
                                       TraceRecorder* trace) {
    logger_ = logger;
    trace_ = trace;
    if (metrics == metrics_) {
        return;
    }
    metrics_ = metrics;
    stalls_metric_ = kNoMetric;
    beats_metric_ = kNoMetric;
    last_stall_ms_metric_ = kNoMetric;
    page_fault_delta_metric_ = kNoMetric;
    if (metrics_ == nullptr) {
        return;
    }
    stalls_metric_ = metrics_->add_counter("app.ui_thread.stalls");
    beats_metric_ = metrics_->add_counter("app.ui_thread.beats");
    last_stall_ms_metric_ = metrics_->add_gauge("app.ui_thread.last_stall_ms");
    page_fault_delta_metric_ = metrics_->add_gauge("app.ui_thread.last_page_fault_delta");
}

void UiThreadWatchdog::set_page_fault_source(PageFaultSource source, void* context) noexcept {
    page_fault_source_ = source;
    page_fault_context_ = context;
}

void UiThreadWatchdog::set_stack_source(StackSource source, void* context) noexcept {
    stack_source_ = source;
    stack_context_ = context;
}

void UiThreadWatchdog::set_report_sink(ReportSink sink, void* context) noexcept {
    report_sink_ = sink;
    report_context_ = context;
}

void UiThreadWatchdog::reset() noexcept {
    active_ = false;
    in_stall_ = false;
    tick_start_seconds_ = 0.0;
    tick_start_faults_ = ProcessPageFaults{};
    stats_ = Stats{};
}

void UiThreadWatchdog::sample_page_faults(ProcessPageFaults& out) noexcept {
    if (page_fault_source_ == nullptr) {
        out = sample_process_page_faults();
        return;
    }
    out = ProcessPageFaults{};
    if (!page_fault_source_(page_fault_context_, out)) {
        out.valid = false;
    }
}

void UiThreadWatchdog::capture_stack(UiThreadStallReport& report) noexcept {
    const std::size_t capacity = report.stack.size();
    std::size_t count = 0;
    if (stack_source_ != nullptr) {
        count = stack_source_(stack_context_, report.stack.data(), capacity);
    } else {
        count = native_stack_capture(report.stack.data(), capacity);
    }
    report.stack_frames = static_cast<std::uint32_t>(std::min(count, capacity));
}

void UiThreadWatchdog::publish(UiThreadStallReport& report) noexcept {
    if (report_sink_ != nullptr) {
        try {
            report_sink_(report_context_, report);
        } catch (...) {
            // Diagnostics must not unwind the UI thread (ADR-025).
        }
    }
    if (metrics_ != nullptr) {
        const auto stall_ms = milliseconds_of(report.stall_seconds);
        metrics_->increment(stalls_metric_);
        metrics_->set(last_stall_ms_metric_, stall_ms);
        metrics_->set(page_fault_delta_metric_, report.page_fault_delta);
    }
    if (logger_ != nullptr && logger_->enabled(LogLevel::Warn, LogCategory::App)) {
        const auto stall_ms = milliseconds_of(report.stall_seconds);
        const auto threshold_ms = milliseconds_of(report.threshold_seconds);
        char message[256];
        const int written = std::snprintf(
            message, sizeof(message),
            "ui thread stall: %llu ms (threshold %llu ms), page-fault delta %llu (major %llu), "
            "stack frames %u",
            static_cast<unsigned long long>(stall_ms),
            static_cast<unsigned long long>(threshold_ms),
            static_cast<unsigned long long>(report.page_fault_delta),
            static_cast<unsigned long long>(report.major_page_fault_delta),
            static_cast<unsigned>(report.stack_frames));
        if (written > 0) {
            try {
                LogRecord record;
                record.level = LogLevel::Warn;
                record.category = LogCategory::App;
                record.message.assign(
                    message, std::min(static_cast<std::size_t>(written), sizeof(message) - 1));
                record.tick = report.beat;
                (void)logger_->log(std::move(record));
            } catch (...) {
                // A failing sink or allocation never unwinds the UI tick.
            }
        }
    }
    if (trace_ != nullptr && trace_->active()) {
        try {
            trace_->instant("ui_thread_stall", TraceCategory::Frame, 0, report.beat);
        } catch (...) {
        }
    }
}

} // namespace tessera::diagnostics
