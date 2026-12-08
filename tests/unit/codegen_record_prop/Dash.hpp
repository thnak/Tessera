// SPDX-License-Identifier: MIT
// Developer class of the `Dash` fixture (ADR-040, ADR-103): the page that passes object literals
// to `Plot`.
#pragma once

#include "Dash.g.hpp"

namespace demo {

class Dash final : public gen::DashBase<Dash> {
private:
    friend struct gen::DashBase<Dash>;
};

} // namespace demo
