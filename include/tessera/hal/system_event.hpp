// SPDX-License-Identifier: MIT

// The process-level counterpart of `hal::WindowEvent` (ADR-142 section 4): an OS event that belongs
// to no window. It reuses the `OsEventType` taxonomy, so the delivery order, coalescing and
// "requests a frame" rows of docs/specs/os-events-v1.md apply unchanged.

#pragma once

#include "tessera/hal/display.hpp"
#include "tessera/hal/event_reason.hpp"
#include "tessera/hal/memory_pressure.hpp"
#include "tessera/hal/os_event.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace tessera::hal {

// A plain value: no heap, no OS handle.
struct SystemEvent {
    OsEventType type = OsEventType::Resume;
    // Stamped by the platform from one `OsEventSequence`; 0 means "not stamped yet".
    std::uint64_t sequence = 0;
    // Monotonic nanoseconds; a test supplies its own so a replay is deterministic.
    std::int64_t timestamp_ns = 0;
    // The display a display event is about, otherwise `kNoDisplayId`.
    DisplayId display = kNoDisplayId;
    EventReason reason = EventReason::Unspecified;
    // The memory-pressure hint level (`MemoryPressure`; Advisory when the source cannot tell).
    MemoryPressureLevel level = MemoryPressureLevel::Advisory;

    friend constexpr bool operator==(const SystemEvent&, const SystemEvent&) = default;
};

// True for the types that belong to the process and not to a window: display topology and
// capability, appearance and settings, power, session and system, and input-device changes.
// Window lifecycle, fold and per-window metrics types are false.
[[nodiscard]] bool system_event_type_is_valid(OsEventType type) noexcept;

// Coalesces and orders one tick's raw events into `out` (which must not overlap `raw`) and returns
// the count written. Types that `os_event_coalesces` collapse, per display, into the first
// occurrence (newest sequence, timestamp and display, merged reason); every other event is kept.
// The result is stably ordered by `os_event_order_rank`. A short `out` keeps the earliest events.
// Allocation-free.
std::size_t coalesce_system_events(std::span<const SystemEvent> raw,
                                   std::span<SystemEvent> out) noexcept;

} // namespace tessera::hal
