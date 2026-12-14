// SPDX-License-Identifier: MIT
//
// The pimpl layout of `CapturePressureHost` (include/tessera/appfw/capture_pressure_host.hpp),
// private to the module like `capture_pipeline_impl.hpp`: the host's TU is the only one that
// names the layout. Not installed.

#pragma once

#include "tessera/appfw/capture_pressure_host.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_registry.hpp"

namespace tessera::appfw {

class CapturePipelineService;
class FramePool;
class PressureRegistry;

namespace detail {

class CapturePressureHostImpl {
public:
    CapturePressureHostImpl(CapturePipelineService& pipeline_in, FramePool& pool_in,
                            HeavyBudget budget_in);

    bool attach(PressureRegistry& registry);
    void detach() noexcept;

    // The pipeline service and pool are borrowed (see the public header's ownership note).
    // `owner` is the public facade the sink lambdas call through (set by the facade's ctor
    // once this impl exists).
    CapturePressureHost* owner = nullptr;
    CapturePipelineService* pipeline = nullptr;
    FramePool* pool = nullptr;
    // The tracker the pipeline charges. Owned here unless `adopt_tracker` repoints it at the
    // caller's tracker (borrowed; see the public header). `tracker_ptr` is the one the facade
    // reads through; `owned_tracker` is the storage when not adopted.
    HeavyBudgetTracker owned_tracker;
    HeavyBudgetTracker* tracker_ptr = nullptr;
    PressureRegistration pressure_registration;
    PressureRegistry* attached_registry = nullptr;
    bool degraded = false;
};

} // namespace detail

} // namespace tessera::appfw
