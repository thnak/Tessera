// SPDX-License-Identifier: MIT
//
// The reactive cells of `PermissionService` (gap G7): one permission's published face and the
// fixed array of them. Split out of `permission_service.cpp` for the file-size rule, along the
// line the reactive publication already had: the state machine and its rules stay there, the
// `Observable` trio a state is published to lives here. Private to the module - the public
// accessors are `PermissionService::permission_state` / `permission_state_name` /
// `permission_usable` on the service itself.

#pragma once

#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/permission.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace tessera::appfw::detail {

// One permission's reactive face: the typed state, its stable name (the scalar cell a TSX
// component binds - the services manifest has no enumerator type, so the same trio `LiveHub`
// publishes as status/connected) and the usable predicate. Non-movable, because each
// `Observable` attaches a scheduler ticket and the service hands out their addresses; owned by
// the impl, so the six tickets detach when the impl dies and a late completion holds only a
// `weak_ptr` to it and can never publish into freed cells.
struct PermissionCells {
    PermissionCells(ui::UpdateScheduler& scheduler, PermissionState initial)
        : state(scheduler, initial),
          name(scheduler, std::string(permission_state_name(initial))),
          usable(scheduler, permission_usable(initial)) {}

    PermissionCells(const PermissionCells&) = delete;
    PermissionCells& operator=(const PermissionCells&) = delete;
    PermissionCells(PermissionCells&&) = delete;
    PermissionCells& operator=(PermissionCells&&) = delete;

    // Publishes a learned state. `Observable::set()` compares first, so re-learning the state
    // the table already held (a repeated policy answer, a refresh with no change) costs nothing
    // and notifies nobody - the coalescing the service header promises is this compare plus
    // Observable's one-notification-per-flush. The bool cell is part of the same trio, so a
    // `Denied` -> `PermanentlyDenied` step publishes the state and name cells only.
    void publish(PermissionState next) {
        (void)state.set(next);
        (void)name.set(std::string(permission_state_name(next)));
        (void)usable.set(permission_usable(next));
    }

    Observable<PermissionState> state;
    Observable<std::string> name;
    Observable<bool> usable;
};

using PermissionCellsArray = std::array<PermissionCells, kPermissionCount>;

// The fixed array of cells, built once at construction (six permissions, so no keyed map and no
// allocation on first use - the whole reason the service's three accessors can be `noexcept`).
// Seeded with the initial table, not published: each cell is constructed holding the platform's
// current answer (version 0, nothing queued), so a subscriber's first flush is silent.
[[nodiscard]] inline PermissionCellsArray
make_permission_cells(ui::UpdateScheduler& scheduler,
                      const std::array<PermissionState, kPermissionCount>& seeded) {
    return PermissionCellsArray{
        PermissionCells{scheduler, seeded[0]}, PermissionCells{scheduler, seeded[1]},
        PermissionCells{scheduler, seeded[2]}, PermissionCells{scheduler, seeded[3]},
        PermissionCells{scheduler, seeded[4]}, PermissionCells{scheduler, seeded[5]},
    };
}

// The initial table, read from the platform without prompting, so a permission the user already
// granted does not look `NotDetermined` on the first read. A permission this build cannot ask
// about seeds `NotDetermined`, as it always has.
[[nodiscard]] inline std::array<PermissionState, kPermissionCount>
seed_permission_states(PermissionBackend& backend,
                       const PermissionBackendCapabilities& capabilities) {
    std::array<PermissionState, kPermissionCount> seeded{};
    seeded.fill(PermissionState::NotDetermined);
    for (std::size_t index = 0; index < kPermissionCount; ++index) {
        const auto permission = static_cast<Permission>(index);
        if (capabilities.supports(permission)) {
            seeded[index] = backend.status(permission);
        }
    }
    return seeded;
}

} // namespace tessera::appfw::detail
