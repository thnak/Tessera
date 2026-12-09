// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

// The one place a behavior's `Services` is assembled (ADR-110, docs/specs/dom-substitutes-v1.md
// section 9). The generated `attach_behaviors(router)` calls it, so the host-owned fields - the
// layout read model, the window title sink, the clipboard - reach every behavior of the window
// through the router the component was attached to, and a host that supplies none leaves them null,
// which each behavior already treats as "unavailable".
namespace tessera::ui::behavior {

[[nodiscard]] inline Services make_services(InputRouter& router) {
    Services services;
    if (const Services* host = router.host_services(); host != nullptr) {
        services = *host;
    }
    services.router = &router;
    return services;
}

} // namespace tessera::ui::behavior
