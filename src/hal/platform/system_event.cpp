// SPDX-License-Identifier: MIT

#include "tessera/hal/system_event.hpp"

namespace tessera::hal {

bool system_event_type_is_valid(OsEventType type) noexcept {
    switch (type) {
    case OsEventType::DisplayAdded:
    case OsEventType::DisplayRemoved:
    case OsEventType::DisplayChanged:
    case OsEventType::DisplayModeChanged:
    case OsEventType::RefreshRateChanged:
    case OsEventType::VrrChanged:
    case OsEventType::HdrChanged:
    case OsEventType::ColorGamutChanged:
    case OsEventType::InputDeviceChanged:
    case OsEventType::ThemeChanged:
    case OsEventType::AccentColorChanged:
    case OsEventType::HighContrastChanged:
    case OsEventType::ReducedMotionChanged:
    case OsEventType::TextScaleChanged:
    case OsEventType::LocaleChanged:
    case OsEventType::EnvironmentChanged:
    case OsEventType::PowerSourceChanged:
    case OsEventType::BatterySaverChanged:
    case OsEventType::ThermalStateChanged:
    case OsEventType::Suspend:
    case OsEventType::Resume:
    case OsEventType::ScreenOff:
    case OsEventType::ScreenOn:
    case OsEventType::SessionLocked:
    case OsEventType::SessionUnlocked:
    case OsEventType::MemoryPressure:
    case OsEventType::ScreenCaptureChanged:
    case OsEventType::ShutdownRequested:
        return true;
    default:
        return false;
    }
}

std::size_t coalesce_system_events(std::span<const SystemEvent> raw,
                                   std::span<SystemEvent> out) noexcept {
    std::size_t count = 0;
    for (const SystemEvent& event : raw) {
        if (!os_event_is_known(event.type)) {
            continue;
        }
        if (os_event_coalesces(event.type)) {
            bool merged = false;
            for (std::size_t index = 0; index < count; ++index) {
                SystemEvent& kept = out[index];
                if (kept.type == event.type && kept.display == event.display) {
                    const EventReason reason = merge_event_reason(kept.reason, event.reason);
                    kept = event;
                    kept.reason = reason;
                    merged = true;
                    break;
                }
            }
            if (merged) {
                continue;
            }
        }
        if (count < out.size()) {
            out[count++] = event;
        }
    }
    // A stable insertion sort by category rank: at most kMaxSystemEvents elements, no allocation
    // (std::stable_sort may allocate its merge buffer).
    for (std::size_t index = 1; index < count; ++index) {
        const SystemEvent key = out[index];
        const int rank = os_event_order_rank(key.type);
        std::size_t slot = index;
        while (slot > 0 && os_event_order_rank(out[slot - 1].type) > rank) {
            out[slot] = out[slot - 1];
            --slot;
        }
        out[slot] = key;
    }
    return count;
}

} // namespace tessera::hal
