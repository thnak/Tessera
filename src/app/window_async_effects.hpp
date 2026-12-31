// SPDX-License-Identifier: MIT
//
// The group's async effect services (ADR-104 follow-up 3, issue #1524): the completion queue,
// `TaskScope` and `AsyncEffectHost` `WindowDevice` owns and provides next to its `TimerHost`.
// Private to src/app; see `window_async_effects.cpp` for the failure routing and drain rules.

#pragma once

#include "device_retirement.hpp"
#include "tessera/appfw/async_effect_host.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_executor.hpp"
#include "window_file_dialogs.hpp"

#include <cstddef>
#include <memory>
#include <string_view>

namespace tessera::runtime {
class Clock;
class IoHealthMetrics;
class TimerQueue;
class WorkerIoExecutor;
} // namespace tessera::runtime

namespace tessera::diagnostics {
class Logger;
} // namespace tessera::diagnostics

namespace tessera::app::detail {

struct WindowAsyncEffects {
    // Declared first so the scope and host, which borrow it, are destroyed before it.
    runtime::CompletionQueue completions;
    // Replaced device generations whose cache worker has not finished yet (device_retirement.hpp).
    RetiredDevices retired;
    appfw::TaskScope scope;
    appfw::AsyncEffectHost host;
    diagnostics::Logger* logger = nullptr;
    diagnostics::MetricsRegistry* metrics = nullptr;
    std::size_t failures_metric = diagnostics::MetricsRegistry::kInvalidMetric;

    // The clock, timer queue and diagnostics collaborators are borrowed and must outlive this
    // object. Registers the `async.effect.failures` counter when a metrics registry is provided
    // and installs the default diagnostics failure sink.
    WindowAsyncEffects(runtime::Clock& clock, runtime::TimerQueue& timers, diagnostics::Logger* log,
                       diagnostics::MetricsRegistry* metric);
    // Out of line: `io_health` holds an incomplete `IoHealthMetrics` here.
    ~WindowAsyncEffects();

    // The per-tick I/O-health publisher (issue #1859). Registered once against the group's
    // registry; null when the caller supplied none. `WindowDevice` attaches the image-decode
    // executor to the runtime loop, which publishes it once per tick.
    std::unique_ptr<runtime::IoHealthMetrics> io_health;

    // ADR-147: a shutdown that abandoned a worker is counted. The group reports what was abandoned
    // in the process during its lifetime (its own pools, the pipeline cache, net images, and any
    // app pool destroyed before it) once, after its pools are gone: no tick follows to publish it.
    runtime::AbandonmentTotals abandonment_baseline = runtime::abandonment_totals();
    std::size_t abandoned_workers_metric = diagnostics::MetricsRegistry::kInvalidMetric;
    std::size_t abandoned_tasks_metric = diagnostics::MetricsRegistry::kInvalidMetric;
    void report_abandonment() noexcept;

    // Runs queued task continuations (the loop calls this when an attached queue replaced the
    // group's own; see `WindowDevice::pump_async_completions`). Returns how many ran.
    std::size_t drain(std::size_t budget);

    // `useFileDialog`'s dialogs (window_file_dialogs.cpp), made on first use. It posts to
    // `completions`, as the executor below does: both are declared after it.
    std::unique_ptr<WindowFileDialogs> file_dialogs;

    // The content thread (`WindowHost::content_executor`), made on first use. It posts to
    // `completions` and joins its thread when it goes.
    std::unique_ptr<runtime::WorkerIoExecutor> content_executor;

private:
    static void failure_sink(void* context, std::string_view effect,
                             std::string_view message) noexcept;
    void route_failure(std::string_view effect, std::string_view message) noexcept;
};

} // namespace tessera::app::detail
