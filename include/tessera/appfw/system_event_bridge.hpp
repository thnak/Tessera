// SPDX-License-Identifier: MIT
//
// The observable bridge for process-level system events (ADR-142 landing 4): a typed
// `Observable<SystemEventBatch>` owned by the app scope, published once per tick with the
// platform's drained, coalesced and ordered `hal::SystemEvent`s. Services observe it through the
// existing `Observable` subscription path, so notifications coalesce to one scheduler flush per
// tick, no callback runs inside the platform callback, and an unchanged batch costs no
// notification.
//
// Issue #1849 adds per-class typed cells on top of that batch - device arrival/removal, power and
// sleep, session lock, display configuration and input devices - using the same `Observable`
// subscription path. They are the same seam, not a second event path: `publish` feeds both, and a
// cell is set only when the tick's batch contains that class, so an unchanged batch notifies
// nothing. The full batch stays the complete record; a cell carries up to
// `kMaxTypedSystemEventBatch` events of its class per tick.

#pragma once

#include "tessera/appfw/observable.hpp"
#include "tessera/hal/system_event.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace tessera::appfw {

// The platform ring holds at most 64 events (`kMaxSystemEvents`); one tick's drained batch fits
// that bound after coalescing.
inline constexpr std::size_t kMaxSystemEventBatch = 64;

// One tick's delivered system events, in the platform's section 3 order. A plain value: no heap.
struct SystemEventBatch {
    std::array<hal::SystemEvent, kMaxSystemEventBatch> events{};
    std::uint8_t count = 0;

    [[nodiscard]] std::span<const hal::SystemEvent> span() const noexcept {
        return std::span<const hal::SystemEvent>(events.data(), count);
    }

    friend constexpr bool operator==(const SystemEventBatch&, const SystemEventBatch&) = default;
};

// The typed cells' grouping of `OsEventType`. `Other` is everything without a cell; an event of
// that class reaches only the generic `events()` batch.
enum class SystemEventClass : std::uint8_t {
    Other,
    // A device arrived or left. Displays have normalized events (`DisplayAdded`/`DisplayRemoved`);
    // camera devices are the capture service's own `devices()` observable, not this taxonomy.
    Device,
    // Power source, battery saver, thermal state, suspend/resume and screen on/off.
    Power,
    // Session lock/unlock (a locked workstation or a switched user).
    Session,
    // Display configuration: a mode, refresh, VRR/HDR/gamut, scale, work area or safe area change.
    Display,
    // A raw input device appeared, left or re-enumerated.
    InputDevice,
    Environment,
};

// The class `type` belongs to. Total: every enumerator maps, unknown values map to `Other`.
[[nodiscard]] constexpr SystemEventClass system_event_class(hal::OsEventType type) noexcept {
    using hal::OsEventType;
    switch (type) {
    case OsEventType::DisplayAdded:
    case OsEventType::DisplayRemoved:
        return SystemEventClass::Device;
    case OsEventType::PowerSourceChanged:
    case OsEventType::BatterySaverChanged:
    case OsEventType::ThermalStateChanged:
    case OsEventType::Suspend:
    case OsEventType::Resume:
    case OsEventType::ScreenOff:
    case OsEventType::ScreenOn:
        return SystemEventClass::Power;
    case OsEventType::SessionLocked:
    case OsEventType::SessionUnlocked:
        return SystemEventClass::Session;
    case OsEventType::DpiChanged:
    case OsEventType::ScaleChanged:
    case OsEventType::OrientationChanged:
    case OsEventType::DisplayChanged:
    case OsEventType::DisplayModeChanged:
    case OsEventType::RefreshRateChanged:
    case OsEventType::VrrChanged:
    case OsEventType::HdrChanged:
    case OsEventType::ColorGamutChanged:
    case OsEventType::SafeAreaChanged:
    case OsEventType::WorkAreaChanged:
        return SystemEventClass::Display;
    case OsEventType::EnvironmentChanged:
        return SystemEventClass::Environment;
    case OsEventType::InputDeviceChanged:
        return SystemEventClass::InputDevice;
    default:
        return SystemEventClass::Other;
    }
}

// One class's slice of a tick. Bounded and heap-free, like the generic batch. A class with more
// than this many events in one tick keeps the earliest (the generic batch has them all).
inline constexpr std::size_t kMaxTypedSystemEventBatch = 8;

struct TypedSystemEventBatch {
    std::array<hal::SystemEvent, kMaxTypedSystemEventBatch> events{};
    std::uint8_t count = 0;

    [[nodiscard]] std::span<const hal::SystemEvent> span() const noexcept {
        return std::span<const hal::SystemEvent>(events.data(), count);
    }

    friend constexpr bool operator==(const TypedSystemEventBatch&,
                                     const TypedSystemEventBatch&) = default;
};

class SystemEventBridge {
public:
    // `scheduler` is the app's (or a headless test's) `UpdateScheduler`; it must outlive the
    // bridge.
    explicit SystemEventBridge(ui::UpdateScheduler& scheduler)
        : events_(scheduler, SystemEventBatch{}),
          devices_(scheduler, TypedSystemEventBatch{}),
          power_(scheduler, TypedSystemEventBatch{}),
          session_(scheduler, TypedSystemEventBatch{}),
          display_(scheduler, TypedSystemEventBatch{}),
          input_devices_(scheduler, TypedSystemEventBatch{}),
          environment_(scheduler, TypedSystemEventBatch{}) {}

    SystemEventBridge(const SystemEventBridge&) = delete;
    SystemEventBridge& operator=(const SystemEventBridge&) = delete;
    SystemEventBridge(SystemEventBridge&&) = delete;
    SystemEventBridge& operator=(SystemEventBridge&&) = delete;

    // Takes one tick's drained events (already in section 3 order and coalesced by the platform).
    // An empty span is a no-op; an oversized span keeps the first kMaxSystemEventBatch events.
    // Returns true when any observable value moved (the next scheduler flush notifies observers).
    bool publish(std::span<const hal::SystemEvent> events) {
        if (events.empty()) {
            return false;
        }
        SystemEventBatch batch;
        const std::size_t count = std::min(events.size(), batch.events.size());
        std::copy_n(events.begin(), count, batch.events.begin());
        batch.count = static_cast<std::uint8_t>(count);
        bool moved = events_.set(std::move(batch));

        // The per-class cells see the same tick. Each is set only when it has an event, so a tick
        // that carries none of a class leaves that cell (and its observers) untouched.
        TypedSystemEventBatch devices;
        TypedSystemEventBatch power;
        TypedSystemEventBatch session;
        TypedSystemEventBatch display;
        TypedSystemEventBatch input_devices;
        TypedSystemEventBatch environment;
        for (const hal::SystemEvent& event : events) {
            TypedSystemEventBatch* cell = nullptr;
            switch (system_event_class(event.type)) {
            case SystemEventClass::Device:
                cell = &devices;
                break;
            case SystemEventClass::Power:
                cell = &power;
                break;
            case SystemEventClass::Session:
                cell = &session;
                break;
            case SystemEventClass::Display:
                cell = &display;
                break;
            case SystemEventClass::InputDevice:
                cell = &input_devices;
                break;
            case SystemEventClass::Environment:
                cell = &environment;
                break;
            case SystemEventClass::Other:
                break;
            }
            if (cell != nullptr && cell->count < cell->events.size()) {
                cell->events[cell->count++] = event;
            }
        }
        const bool devices_moved = set_if_present(devices_, devices);
        const bool power_moved = set_if_present(power_, power);
        const bool session_moved = set_if_present(session_, session);
        const bool display_moved = set_if_present(display_, display);
        const bool input_devices_moved = set_if_present(input_devices_, input_devices);
        const bool environment_moved = set_if_present(environment_, environment);
        return moved || devices_moved || power_moved || session_moved || display_moved ||
               input_devices_moved || environment_moved;
    }

    // The complete tick, in section 3 order.
    [[nodiscard]] Observable<SystemEventBatch>& events() noexcept {
        return events_;
    }
    [[nodiscard]] const Observable<SystemEventBatch>& events() const noexcept {
        return events_;
    }
    // Device arrival/removal (DisplayAdded/DisplayRemoved).
    [[nodiscard]] Observable<TypedSystemEventBatch>& devices() noexcept {
        return devices_;
    }
    [[nodiscard]] const Observable<TypedSystemEventBatch>& devices() const noexcept {
        return devices_;
    }
    // Power source, sleep/resume, screen, battery saver and thermal state.
    [[nodiscard]] Observable<TypedSystemEventBatch>& power() noexcept {
        return power_;
    }
    [[nodiscard]] const Observable<TypedSystemEventBatch>& power() const noexcept {
        return power_;
    }
    // Session lock/unlock.
    [[nodiscard]] Observable<TypedSystemEventBatch>& session() noexcept {
        return session_;
    }
    [[nodiscard]] const Observable<TypedSystemEventBatch>& session() const noexcept {
        return session_;
    }
    // Display configuration: mode, refresh, VRR/HDR/gamut, scale, work and safe areas.
    [[nodiscard]] Observable<TypedSystemEventBatch>& display() noexcept {
        return display_;
    }
    [[nodiscard]] const Observable<TypedSystemEventBatch>& display() const noexcept {
        return display_;
    }
    // Raw input devices (InputDeviceChanged).
    [[nodiscard]] Observable<TypedSystemEventBatch>& input_devices() noexcept {
        return input_devices_;
    }
    [[nodiscard]] const Observable<TypedSystemEventBatch>& input_devices() const noexcept {
        return input_devices_;
    }

    // The OS persisted environment changed (EnvironmentChanged): read it again, the event carries
    // no names and no values.
    [[nodiscard]] Observable<TypedSystemEventBatch>& environment() noexcept {
        return environment_;
    }
    [[nodiscard]] const Observable<TypedSystemEventBatch>& environment() const noexcept {
        return environment_;
    }

private:
    static bool set_if_present(Observable<TypedSystemEventBatch>& target,
                               const TypedSystemEventBatch& batch) {
        return batch.count != 0 && target.set(batch);
    }

    Observable<SystemEventBatch> events_;
    Observable<TypedSystemEventBatch> devices_;
    Observable<TypedSystemEventBatch> power_;
    Observable<TypedSystemEventBatch> session_;
    Observable<TypedSystemEventBatch> display_;
    Observable<TypedSystemEventBatch> input_devices_;
    Observable<TypedSystemEventBatch> environment_;
};

} // namespace tessera::appfw
