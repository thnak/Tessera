// SPDX-License-Identifier: MIT
//
// The group's async effect services (ADR-104 follow-up 3, issue #1524): construction, default
// failure routing to ADR-025 diagnostics, the completion wake, and draining the group's own queue
// when a host attached another one to the loop.

#include "tessera/app/window_device.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "window_async_effects.hpp"
#include "window_impl.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::app::detail {
namespace {

// Bounded like the host's last-failure text, so a failing effect that re-runs every frame cannot
// grow the log line or the allocation.
constexpr std::size_t kMaxEffectNameBytes = 64;
constexpr std::size_t kMaxMessageBytes = 256;

} // namespace

WindowAsyncEffects::WindowAsyncEffects(runtime::Clock& clock, runtime::TimerQueue& timers,
                                       diagnostics::Logger* log,
                                       diagnostics::MetricsRegistry* metric)
    : scope(clock, completions),
      host(scope, clock, timers, completions),
      logger(log),
      metrics(metric) {
    if (metrics != nullptr) {
        failures_metric = metrics->add_counter("async.effect.failures");
        // Registers the `io.<lane>.*` series once (issue #1859). Publishing is per tick from the
        // runtime loop, so this object only has to live as long as the loop's borrowed pointer.
        io_health = std::make_unique<runtime::IoHealthMetrics>(*metrics);
        abandoned_workers_metric = metrics->add_counter("io.shutdown.abandoned_workers");
        abandoned_tasks_metric = metrics->add_counter("io.shutdown.abandoned_tasks");
    }
    host.set_failure_sink(&WindowAsyncEffects::failure_sink, this);
}

WindowAsyncEffects::~WindowAsyncEffects() = default;

void WindowAsyncEffects::report_abandonment() noexcept {
    const runtime::AbandonmentTotals now = runtime::abandonment_totals();
    const std::size_t workers = now.workers - abandonment_baseline.workers;
    const std::size_t tasks = now.tasks - abandonment_baseline.tasks;
    abandonment_baseline = now;
    if (workers == 0 && tasks == 0) {
        return;
    }
    if (metrics != nullptr) {
        metrics->increment(abandoned_workers_metric, workers);
        metrics->increment(abandoned_tasks_metric, tasks);
    }
    if (logger == nullptr) {
        return;
    }
    try {
        (void)logger->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::Async,
                          "shutdown deadline passed: abandoned " + std::to_string(workers) +
                              " worker(s) and " + std::to_string(tasks) + " queued task(s)");
    } catch (...) {
        // Teardown reporting never unwinds a destructor.
    }
}

std::size_t WindowAsyncEffects::drain(std::size_t budget) {
    return completions.run(budget);
}

void WindowAsyncEffects::failure_sink(void* context, std::string_view effect,
                                      std::string_view message) noexcept {
    static_cast<WindowAsyncEffects*>(context)->route_failure(effect, message);
}

void WindowAsyncEffects::route_failure(std::string_view effect, std::string_view message) noexcept {
    if (metrics != nullptr) {
        metrics->increment(failures_metric);
    }
    if (logger == nullptr) {
        return;
    }
    try {
        std::string text;
        text.reserve(40 + kMaxEffectNameBytes + kMaxMessageBytes);
        text.append("async effect `");
        text.append(effect.substr(0, kMaxEffectNameBytes));
        text.append("` failed: ");
        text.append(message.substr(0, kMaxMessageBytes));
        (void)logger->log(diagnostics::LogLevel::Error, diagnostics::LogCategory::Async,
                          std::move(text));
    } catch (...) {
        // Failure routing is noexcept (it runs inside the effect host's report_failure); an
        // allocation failure here must not escape into the frame loop.
    }
}

} // namespace tessera::app::detail

namespace tessera::app {

runtime::IoTaskExecutor* WindowHost::content_executor() {
    detail::WindowAsyncEffects& async = *impl_->group->async_;
    if (async.content_executor == nullptr && impl_->group->loop_ != nullptr) {
        runtime::WorkerIoExecutor::Config config;
        // One thread: ThorVG draws with a raster pool of the thread that made the canvas. The
        // unused background lane is kept at its smallest.
        config.workers = 1;
        config.max_in_flight = 64;
        config.background_max_in_flight = 1;
        config.background_workers = 1;
        config.background_queue_capacity = 1;
        async.content_executor =
            std::make_unique<runtime::WorkerIoExecutor>(async.completions, config);
    }
    return async.content_executor.get();
}

void WindowHost::content_ready() {
    if (impl_->group->loop_ != nullptr) {
        impl_->group->loop_->request_frame();
    }
}


void WindowDevice::set_completion_wake(runtime::CompletionQueue* completions) {
    if (completions == nullptr || platform_ == nullptr) {
        return;
    }
    // The platform owns the process wake (ADR-142); a post from any thread ends its parked wait.
    completions->set_wake([](void* context) { static_cast<hal::Platform*>(context)->wake(); },
                          platform_.get());
}

appfw::AsyncEffectHost& WindowDevice::async_effect_host() noexcept {
    return async_->host;
}

void WindowDevice::pump_async_completions() {
    constexpr std::size_t kDrainBudget = 64;
    poll_fonts();
    if (async_ == nullptr || loop_ == nullptr) {
        return;
    }
    runtime::CompletionQueue& queue = async_->completions;
    async_->retired.poll(queue);
    // With the loop draining this queue itself (the common case) its tick already ran it.
    if (loop_->completion_queue() == &queue || queue.empty()) {
        return;
    }
    (void)async_->drain(kDrainBudget);
    if (!queue.empty()) {
        // More than one tick's budget queued: keep the loop awake for the remainder rather than
        // parking on a completion the loop's own queue check cannot see.
        loop_->request_frame();
    }
}

} // namespace tessera::app
