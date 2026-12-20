// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/clock.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace tessera::diagnostics {

class Logger;
class MetricsRegistry;
class TraceRecorder;

// Process page-fault counters sampled around a UI-thread tick (issue #1859, ADR-147 decision 4).
// `total` counts minor and major faults; `major` is 0 on platforms that report only a total
// (Windows). `valid` is false when the platform gave no answer, and callers must not treat zeros
// as a measurement in that case.
struct ProcessPageFaults {
    std::uint64_t total = 0;
    std::uint64_t major = 0;
    bool valid = false;
};

// Reads the OS page-fault counters with no heap allocation: `getrusage(RUSAGE_SELF)` on
// Linux/Android/macOS and `GetProcessMemoryInfo` on Windows. It is a syscall, so the watchdog
// samples it at the tick boundaries rather than per draw.
[[nodiscard]] ProcessPageFaults sample_process_page_faults() noexcept;

// The maximum captured frames in `UiThreadStallReport::stack`.
inline constexpr std::size_t kUiThreadWatchdogStackFrames = 16;

// One UI-thread stall: the tick ran longer than the threshold. `page_fault_delta` and
// `major_page_fault_delta` are the process-wide counter differences between this tick's begin and
// end samples; `page_faults_valid` is true only when both samples were valid and monotonic.
// `stack` is the bounded stack captured at the reporting heartbeat (empty on platforms without
// stack capture), and `beat` is the completed-tick number that reported it.
struct UiThreadStallReport {
    double stall_seconds = 0.0;
    double threshold_seconds = 0.0;
    std::uint64_t beat = 0;
    std::uint64_t page_faults = 0;
    std::uint64_t major_page_faults = 0;
    std::uint64_t page_fault_delta = 0;
    std::uint64_t major_page_fault_delta = 0;
    bool page_faults_valid = false;
    std::uint32_t stack_frames = 0;
    std::array<std::uintptr_t, kUiThreadWatchdogStackFrames> stack{};
};

// Watches UI-thread ticks for stalls and records one report per stall episode (a stall followed by
// a healthy tick ends the episode). The caller brackets its active iteration with `begin_tick()`
// and `end_tick()` (or the RAII `TickScope`), so idle parking between ticks is not measured.
// Measurement is deterministic under `runtime::ManualClock`.
//
// On a report the watchdog invokes the optional report sink, logs a `Warn` record on
// `LogCategory::App` when enabled, updates the `app.ui_thread.*` counters/gauges, and writes an
// `ui_thread_stall` trace marker (with tracing compiled in). Diagnostics failures never unwind the
// UI thread: the sink and logger calls are guarded at this boundary.
class UiThreadWatchdog final {
public:
    struct Config {
        // A tick longer than this is a stall. Non-finite or non-positive values use the default.
        double stall_threshold_seconds = 0.5;
        // Capture the bounded stack on a reporting heartbeat. Off skips native stack capture.
        bool capture_stack = true;
    };

    struct Stats {
        std::uint64_t beats = 0;
        std::uint64_t stalls = 0;
        double last_stall_seconds = 0.0;
        std::uint64_t last_page_fault_delta = 0;
    };

    // Injectable seams for deterministic tests; a null source uses the native implementation. A
    // page-fault source returns false (or sets `out.valid = false`) when no measurement is
    // available.
    using PageFaultSource = bool (*)(void* context, ProcessPageFaults& out);
    using StackSource = std::size_t (*)(void* context, std::uintptr_t* frames,
                                        std::size_t capacity);
    using ReportSink = void (*)(void* context, const UiThreadStallReport& report);

    explicit UiThreadWatchdog(runtime::Clock& clock) noexcept;
    UiThreadWatchdog(runtime::Clock& clock, Config config) noexcept;

    UiThreadWatchdog(const UiThreadWatchdog&) = delete;
    UiThreadWatchdog& operator=(const UiThreadWatchdog&) = delete;
    UiThreadWatchdog(UiThreadWatchdog&&) = delete;
    UiThreadWatchdog& operator=(UiThreadWatchdog&&) = delete;

    // RAII begin/end pair for a UI tick, so early returns still close the heartbeat. A nested
    // scope (a live-resize callback inside a group tick) does not open or close a second sample;
    // the outer owner measures the whole tick.
    class TickScope final {
    public:
        explicit TickScope(UiThreadWatchdog& watchdog) noexcept
            : watchdog_(&watchdog),
              owner_(!watchdog.active_) {
            if (owner_) {
                watchdog_->begin_tick();
            }
        }
        ~TickScope() {
            if (owner_) {
                (void)watchdog_->end_tick();
            }
        }
        TickScope(const TickScope&) = delete;
        TickScope& operator=(const TickScope&) = delete;
        TickScope(TickScope&&) = delete;
        TickScope& operator=(TickScope&&) = delete;

    private:
        UiThreadWatchdog* watchdog_ = nullptr;
        bool owner_ = false;
    };

    // Brackets one active UI-thread tick. Calls must be paired; a nested begin without an end
    // replaces the open sample.
    void begin_tick() noexcept;
    // Closes the open tick, updates `stats()`, and returns true when this tick emitted a report.
    [[nodiscard]] bool end_tick() noexcept;

    // Borrowed diagnostics collaborators; all may be null. Call once after construction (or when
    // replacing the metrics registry) so the metric slots are registered before the first beat.
    void set_diagnostics(Logger* logger, MetricsRegistry* metrics, TraceRecorder* trace);

    void set_page_fault_source(PageFaultSource source, void* context = nullptr) noexcept;
    void set_stack_source(StackSource source, void* context = nullptr) noexcept;
    void set_report_sink(ReportSink sink, void* context = nullptr) noexcept;

    // Clears the open sample, episode latch and counters; metric slots stay registered.
    void reset() noexcept;

    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }
    [[nodiscard]] Config config() const noexcept {
        return config_;
    }

private:
    static constexpr std::size_t kNoMetric = std::numeric_limits<std::size_t>::max();

    void sample_page_faults(ProcessPageFaults& out) noexcept;
    void capture_stack(UiThreadStallReport& report) noexcept;
    void publish(UiThreadStallReport& report) noexcept;

    runtime::Clock* clock_ = nullptr;
    Config config_{};
    PageFaultSource page_fault_source_ = nullptr;
    void* page_fault_context_ = nullptr;
    StackSource stack_source_ = nullptr;
    void* stack_context_ = nullptr;
    ReportSink report_sink_ = nullptr;
    void* report_context_ = nullptr;
    Logger* logger_ = nullptr;
    MetricsRegistry* metrics_ = nullptr;
    TraceRecorder* trace_ = nullptr;
    std::size_t stalls_metric_ = kNoMetric;
    std::size_t beats_metric_ = kNoMetric;
    std::size_t last_stall_ms_metric_ = kNoMetric;
    std::size_t page_fault_delta_metric_ = kNoMetric;
    bool active_ = false;
    bool in_stall_ = false;
    double tick_start_seconds_ = 0.0;
    ProcessPageFaults tick_start_faults_{};
    Stats stats_{};
};

} // namespace tessera::diagnostics
