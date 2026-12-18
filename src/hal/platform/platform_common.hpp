// SPDX-License-Identifier: MIT

// Small shared pieces of the OS platform loops: the fixed source table, deadline arithmetic, and
// the client-tick loop. Header-only and allocation-free so every platform (and the stub) uses the
// same rules without growing a copy.

#pragma once

#include "system_event_queue.hpp"
#include "tessera/hal/event_source.hpp"
#include "tessera/hal/loop_client.hpp"
#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/platform.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace tessera::hal::detail {

inline constexpr double kInfinity = std::numeric_limits<double>::infinity();
// The bounded park a platform without an unbounded OS wait degrades to (same 250 ms idle clamp).
inline constexpr double kPlatformIdleClampSeconds = 0.25;
// A finite wait never trusts a negative or NaN timeout: both mean "poll only".
[[nodiscard]] inline double sanitize_wait(double seconds) noexcept {
    return seconds > 0.0 ? seconds : 0.0;
}
[[nodiscard]] inline double sanitize_deadline(double seconds) noexcept {
    return seconds > 0.0 ? seconds : 0.0;
}

// The wait one pump performs, after the timeout, the client's next deadline and (for a backend
// without an unbounded wait) the idle clamp are combined. The caller still maps infinity to its
// native infinite wait when `supports_infinite` allows it.
[[nodiscard]] inline double pump_wait_seconds(double timeout_seconds, LoopClient* client,
                                              bool supports_infinite, double clamp_seconds) {
    double wait = sanitize_wait(timeout_seconds);
    if (client != nullptr) {
        wait = std::min(wait, sanitize_deadline(client->next_deadline_seconds()));
    }
    if (!supports_infinite && std::isinf(wait)) {
        wait = clamp_seconds;
    }
    return wait;
}

// Fixed-size source table shared by the OS platforms (no allocation on a hot path).
class SourceTable {
public:
    struct Slot {
        EventSourceDesc desc{};
        SourceId id = kInvalidSourceId;
    };

    [[nodiscard]] SourceId add(const EventSourceDesc& desc) {
        if (desc.on_ready == nullptr || (desc.fd < 0 && desc.os_handle == nullptr)) {
            return kInvalidSourceId;
        }
        for (Slot& slot : slots_) {
            if (slot.id == kInvalidSourceId) {
                slot.desc = desc;
                slot.id = next_id_++;
                return slot.id;
            }
        }
        return kInvalidSourceId;
    }
    void remove(SourceId id) noexcept {
        if (id == kInvalidSourceId) {
            return;
        }
        for (Slot& slot : slots_) {
            if (slot.id == id) {
                slot = {};
                return;
            }
        }
    }
    [[nodiscard]] const Slot* slots() const noexcept {
        return slots_.data();
    }
    [[nodiscard]] static constexpr std::size_t capacity() noexcept {
        return kMaxLoopSources;
    }

private:
    std::array<Slot, kMaxLoopSources> slots_{};
    SourceId next_id_ = 1;
};

// Runs the client's tick while it asks for another immediate iteration, bounded by
// `kMaxTicksPerPump`, and reports the next deadline.
inline PumpResult run_client_ticks(LoopClient* client, std::size_t events_dispatched) {
    PumpResult result;
    result.events_dispatched = events_dispatched;
    bool again = false;
    if (client != nullptr) {
        for (std::size_t tick = 0; tick < kMaxTicksPerPump; ++tick) {
            again = client->tick();
            if (!again) {
                break;
            }
        }
    }
    if (again) {
        result.next_deadline_seconds = 0.0;
    } else if (client != nullptr) {
        result.next_deadline_seconds = sanitize_deadline(client->next_deadline_seconds());
    } else {
        result.next_deadline_seconds = kInfinity;
    }
    return result;
}

} // namespace tessera::hal::detail
