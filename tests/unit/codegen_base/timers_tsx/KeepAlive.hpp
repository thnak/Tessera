// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_timers_tsx` fixture (ADR-104, issue #1526): the component
// whose effect opts its interval out of the surface pause with `{ keepAlive: true }`.

#pragma once

#include "KeepAlive.g.hpp"

namespace demo {

class KeepAlive final : public gen::KeepAliveBase<KeepAlive> {
private:
    friend struct gen::KeepAliveBase<KeepAlive>;
};

} // namespace demo
