// SPDX-License-Identifier: MIT
//
// The one place layer 0's window driver meets layer 1's lifecycle state machine. `WindowHost`
// forwards the lifecycle events it already polls (`app::LifecycleSink`); this adapter maps each
// `hal::WindowEvent` onto the portable vocabulary and feeds `Application::dispatch`.
//
// Two rules make the forwarding trustworthy:
//
//   * a forwarded event that carries no lifecycle transition is dropped, not translated into a
//     guessed one, so a resize or a display change can never move the app state;
//   * ordering is the driver's, which is the poll order inside one iteration, so the sequence a
//     service observes is the sequence the platform produced.

#include "tessera/appfw/application.hpp"
#include "tessera/appfw/lifecycle.hpp"
#include "tessera/appfw/pressure_detector.hpp"

#include <memory>

namespace tessera::appfw {
namespace {

class ApplicationLifecycleSink final : public app::LifecycleSink {
public:
    ApplicationLifecycleSink(Application& application, WindowId window)
        : application_(&application),
          window_(window) {}

    void on_window_lifecycle(const hal::WindowEvent& event) override {
        LifecycleSignal signal{};
        if (!lifecycle_signal_for(event.type, signal)) {
            return;
        }
        // A metrics-carrying lifecycle event (a restore, a minimize) is also the platform's newest
        // window snapshot, so the aggregate is updated from it: a `Restored` event whose metrics
        // still say "occluded" leaves the window occluded, which is what the driver's own pause
        // state does with the same pair (src/app/window_lifecycle.cpp).
        if (signal == LifecycleSignal::Restore) {
            (void)application_->apply_window_snapshot(
                window_, event.metrics.focused, event.metrics.occluded, event.metrics.minimized);
            return;
        }
        (void)application_->dispatch(window_, LifecycleEvent{signal});
    }

    // The OS memory-pressure hint is not a lifecycle transition (it moves no app state), so it
    // never reaches `dispatch`: it forwards to the attached detector with the event's
    // platform-mapped level (heavy-memory-v1 section 7; os-events-v1.md section 2.5). Absent a
    // detector this is the documented no-op (ADR-050 section 1 rule 5).
    void on_memory_pressure(const hal::WindowEvent& event) override {
        if (PressureDetector* detector = application_->pressure_detector()) {
            detector->on_os_hint(event.level);
        }
    }

    // Process-level system events (ADR-142 landing 4): one ordered, coalesced batch per tick,
    // handed to the application's lifecycle/pressure/observable dispatch. The span is valid only
    // for this call and is never retained.
    void on_system_events(std::span<const hal::SystemEvent> events) override {
        application_->dispatch_system_events(events);
    }

    // The RHI allocation-failure seam (issue #1790): rendering recorded a terminal allocation
    // failure after evict-and-retry-once; layer 0 forwarded the value and the detector maps it to
    // Critical. `None` is not a failure.
    void on_gpu_allocation_failure(tessera::rendering::rhi::AllocationFailure failure) override {
        if (failure == tessera::rendering::rhi::AllocationFailure::None) {
            return;
        }
        if (PressureDetector* detector = application_->pressure_detector()) {
            detector->note_allocation_failure();
        }
    }

private:
    Application* application_ = nullptr;
    // The window this sink forwards for. One sink per window is what keeps a two-window app's
    // events from folding into one aggregate (issue #180).
    WindowId window_{};
};

} // namespace

std::unique_ptr<app::LifecycleSink> Application::make_lifecycle_sink() {
    return make_lifecycle_sink(kPrimaryWindow);
}

std::unique_ptr<app::LifecycleSink> Application::make_lifecycle_sink(WindowId id) {
    return std::make_unique<ApplicationLifecycleSink>(*this, id);
}

} // namespace tessera::appfw
