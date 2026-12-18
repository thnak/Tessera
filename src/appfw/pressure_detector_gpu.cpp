// SPDX-License-Identifier: MIT
//
// GPU memory-pressure inputs for `PressureDetector` (docs/specs/heavy-memory-v1.md section 7,
// issue #1790). Split from `pressure_detector.cpp` for the file-size budget. The threshold keys on
// the services' declared budgets: the sum of live `GpuBytes` across admitted services plus the
// RHI `DeviceMemoryStats` live allocations, compared to the configured GPU envelope. Driver heap
// budgets are corroboration only: a driver figure below the declared envelope lowers the effective
// ceiling but never escalates on its own — the same threshold check then fires on its own.

#include "tessera/appfw/memory_admission.hpp"
#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace tessera::appfw {
namespace rhi = tessera::rendering::rhi;
namespace {

// The driver's VRAM figure for corroboration: the sum of device-local heap budgets (the VRAM
// heaps), falling back to all reported heaps when no heap is marked device-local. 0 means "not
// reported" (no heaps, or every budget is zero), which leaves the declared ceiling unchanged.
[[nodiscard]] std::uint64_t driver_heap_budget_bytes(const rhi::HeapBudgets& heaps) noexcept {
    if (heaps.count == 0) {
        return 0;
    }
    const std::uint32_t count =
        std::min<std::uint32_t>(heaps.count, static_cast<std::uint32_t>(rhi::kMaxHeapBudgets));
    std::uint64_t local = 0;
    std::uint64_t all = 0;
    bool any_local = false;
    for (std::uint32_t index = 0; index < count; ++index) {
        const rhi::HeapBudget& heap = heaps.heaps[index];
        if (heap.budget_bytes == 0) {
            continue;
        }
        const auto add = [](std::uint64_t& sum, std::uint64_t value) {
            sum = value > std::numeric_limits<std::uint64_t>::max() - sum
                      ? std::numeric_limits<std::uint64_t>::max()
                      : sum + value;
        };
        add(all, heap.budget_bytes);
        if (heap.device_local) {
            add(local, heap.budget_bytes);
            any_local = true;
        }
    }
    return any_local ? local : all;
}

[[nodiscard]] std::uint64_t base_gpu_ceiling(const PressureDetectorConfig& config) noexcept {
    return config.gpu_high_ceiling_bytes != 0 ? config.gpu_high_ceiling_bytes
                                              : config.gpu_envelope_bytes;
}

} // namespace

void PressureDetector::observe_admission(ResourceAdmission& admission) noexcept {
    admission_ = &admission;
}

void PressureDetector::unobserve_admission() noexcept {
    admission_ = nullptr;
}

void PressureDetector::note_gpu_memory(const rhi::DeviceMemoryStats& stats) noexcept {
    // Live device bytes: the allocator's allocation_bytes, never less than the live resource split
    // (a backend or test that fills only buffer_bytes/image_bytes still contributes).
    const std::uint64_t resources = stats.buffer_bytes + stats.image_bytes;
    gpu_device_live_bytes_ = std::max(stats.allocation_bytes, resources);
    const std::uint64_t driver = driver_heap_budget_bytes(stats.heaps);
    gpu_driver_budget_bytes_ = driver;
    gpu_driver_budget_valid_ = driver != 0;
}

std::uint64_t PressureDetector::effective_gpu_ceiling() const noexcept {
    if (config_.gpu_envelope_bytes == 0) {
        return 0;
    }
    const std::uint64_t base = base_gpu_ceiling(config_);
    // Corroboration: only a driver budget below the declared envelope lowers the effective
    // ceiling, and it never raises it above the configured High ceiling.
    if (gpu_driver_budget_valid_ && gpu_driver_budget_bytes_ < config_.gpu_envelope_bytes) {
        return std::min(base, gpu_driver_budget_bytes_);
    }
    return base;
}

std::uint64_t PressureDetector::gpu_ceiling_bytes() const noexcept {
    return effective_gpu_ceiling();
}

std::uint64_t PressureDetector::gpu_live_bytes() const noexcept {
    std::uint64_t total = gpu_device_live_bytes_;
    if (admission_ != nullptr) {
        const std::uint64_t admitted = admission_->totals().live_gpu_bytes;
        const std::uint64_t max = std::numeric_limits<std::uint64_t>::max();
        total = admitted > max - total ? max : total + admitted;
    }
    return total;
}

bool PressureDetector::gpu_threshold_exceeded(PressureSignal& source) const noexcept {
    if (config_.gpu_envelope_bytes == 0) {
        return false;
    }
    const std::uint64_t ceiling = effective_gpu_ceiling();
    if (ceiling == 0) {
        return false;
    }
    const std::uint64_t live = gpu_live_bytes();
    if (live <= ceiling) {
        return false;
    }
    // Attribute the escalation honestly: a crossing past the configured High ceiling is the
    // declared-budget signal; a crossing that only exists because the driver budget lowered the
    // ceiling below the declared one is the driver-budget corroboration signal.
    source = live > base_gpu_ceiling(config_) ? PressureSignal::DeclaredBudget
                                              : PressureSignal::DriverBudgetShrink;
    return true;
}

} // namespace tessera::appfw
