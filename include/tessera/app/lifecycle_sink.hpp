// SPDX-License-Identifier: MIT
//
// The window driver's lifecycle seam (ADR-050 section 1 rule 1: layer 0 gains seams, not concepts).
//
// `WindowHost` already polls normalized `hal::WindowEvent` values and folds them into its own
// driver state (occlusion pause, accessibility snapshots, pacing). Before AF3 it dropped the
// transitions above that fold: a `Focus`, `Blur`, `Minimized`, `Occluded`, `Restored` or `Close`
// reached the driver and nothing else, which is why ADR-050's context section records "no app
// object or app lifecycle". The driver now forwards each of those to an optional sink, in the order
// it polled them, and the layer above derives the app state from them (ADR-050 section 2).
//
// What the driver forwards is exactly what it already has: one `hal::WindowEvent`, no new type and
// no service, store or app-state concept (which layer 0 must never name). This header therefore
// declares an interface only: no library is linked to implement or consume it.

#pragma once

#include "tessera/hal/system_event.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/rhi/device_status.hpp"

#include <span>

namespace tessera::app {

// Implemented above layer 0 (AF3: `appfw::Application`). Every call happens on the UI thread, from
// the driver's event fold, after that iteration's events have been folded into the driver state and
// before input is pumped. An implementation must not block, acquire a device, or mutate the scene:
// the driver owns the scene and the frame, and this call is a state notification.
class LifecycleSink {
public:
    LifecycleSink() = default;
    LifecycleSink(const LifecycleSink&) = delete;
    LifecycleSink& operator=(const LifecycleSink&) = delete;
    virtual ~LifecycleSink() = default;

    // One lifecycle transition, in poll order. The forwarded types are the six ADR-050 section 2
    // derives the desktop app state from: `Focus`, `Blur`, `Minimized`, `Occluded`, `Restored` and
    // `Close`. A metrics snapshot that flips occlusion/minimization is reported as the matching
    // `Occluded`/`Minimized`/`Restored` transition, because a platform (and the deterministic test
    // seam `WindowHost::apply_metrics`) reports the lifecycle through the snapshot rather than an
    // event. `sequence` is the driver's own monotonic counter, so a sink can prove the order it was
    // called in without trusting wall clock time.
    virtual void on_window_lifecycle(const hal::WindowEvent& event) = 0;

    // The OS memory-pressure hint (`hal::WindowEventType::MemoryPressure`), in poll order, on the
    // UI thread from the driver's event fold exactly like the lifecycle calls above - but NOT a
    // lifecycle transition: it moves no app state, requests no frame (`os_event_requests_frame`
    // is false for the type), and carries its `level` (`hal::MemoryPressureLevel`, Advisory when
    // the source cannot tell). appfw's `PressureDetector` maps that level directly to
    // `PressureLevel`. It is a separate defaulted callback rather than a seventh
    // `on_window_lifecycle` type so a sink that only models app state needs no change, and a sink
    // that cares about pressure overrides it. The default is a no-op: a hand-written `main()` that
    // installs no pressure handling keeps today's behaviour exactly (ADR-050 section 1 rule 5).
    virtual void on_memory_pressure(const hal::WindowEvent& /*event*/) {}

    // A terminal RHI allocation failure drained from the device (`Device::take_allocation_failure`,
    // RHI 1.29, issue #1790): a framework cache reported it after its evict-and-retry-once also
    // failed. Like the pressure hint above it is state only - it moves no app state and requests
    // no frame - and layer 0 forwards the RHI value without naming appfw; the app framework maps it
    // to `Critical` through `PressureDetector::note_allocation_failure()`. Defaulted no-op.
    virtual void on_gpu_allocation_failure(tessera::rendering::rhi::AllocationFailure /*failure*/) {
    }

    // Process-level system events (ADR-142 landing 4), drained once per tick boundary from
    // `hal::Platform::poll_system_events` beside the window events, already coalesced and in the
    // os-events-v1 section 3 order. The view is valid for the call; an implementation must not keep
    // it. Defaulted no-op so a sink that models only app state keeps working.
    virtual void on_system_events(std::span<const hal::SystemEvent> /*events*/) {}
};

} // namespace tessera::app
