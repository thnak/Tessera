// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_timers_tsx` fixture (ADR-104, issue #1526). The TSX has only
// inline handlers and inline effects, so there is no `bind::` member to define: the class exists to
// be the `Self` the generated base is instantiated with.

#pragma once

#include "Ticker.g.hpp"

namespace demo {

class Ticker final : public gen::TickerBase<Ticker> {
private:
    friend struct gen::TickerBase<Ticker>;
};

} // namespace demo
