// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::rendering::rhi {

// Device health for the D7 production policy. A loss is recoverable backend state, not an
// exception: operations that can report it (swapchain acquire/present, command `wait()`) return an
// error/false and the caller polls `status()`. After a loss every RHI object created before it is
// invalid and must be destroyed and recreated (the backend generation-guards destructors so a late
// destruction is safe); the device itself can be recreated with `recover()`.
enum class DeviceStatus : std::uint8_t { Ready, Lost };

// RHI 1.29 (issue #1790): the layer-0 allocation-failure seam. A framework cache records the
// terminal failure on the device (`Device::report_allocation_failure`) after its
// evict-and-retry-once also failed; the host drains it with `Device::take_allocation_failure()`
// and forwards it to the app's pressure detector. This is the only value that crosses the seam:
// rendering names no app-framework type, and the detector maps the failure to Critical.
enum class AllocationFailure : std::uint8_t { None, RetryExhausted };

enum class DeviceRecoveryError : std::uint8_t {
    // The backend has no recovery path (null/software backends).
    NotSupported,
    // `recover()` was called while the device is healthy.
    NotLost,
    // This loss was already recovered once and failed; a new loss is needed (one-shot policy).
    AlreadyAttempted,
    // RHI objects from the lost generation are still alive. Destroy them, then retry; this attempt
    // does not consume the one-shot budget.
    ResourcesOutstanding,
    // Device recreation failed (driver/device unavailable). The device stays Lost.
    DeviceCreationFailed,
};

} // namespace tessera::rendering::rhi
