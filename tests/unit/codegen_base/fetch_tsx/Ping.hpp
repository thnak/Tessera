// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Ping` component of the `codegen_fetch_tsx` fixture: an inline
// async effect that awaits a `fetch` (ADR-124).

#pragma once

#include "Ping.g.hpp"

namespace demo {

class Ping final : public gen::PingBase<Ping> {
    friend struct gen::PingBase<Ping>;
};

} // namespace demo
