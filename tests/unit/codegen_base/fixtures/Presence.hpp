// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Presence` fixture (ADR-040): derives from the generated base.
// Presence has no developer bindings, so the class only grants the base friend access.

#pragma once

#include "Presence.g.hpp"

namespace presence {

class Presence final : public gen::PresenceBase<Presence> {
private:
    friend struct gen::PresenceBase<Presence>;
};

} // namespace presence
