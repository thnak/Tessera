// SPDX-License-Identifier: MIT
//
// Developer-owned class of the nested-behavior fixture (ADR-040). Never regenerated.

#pragma once

#include "Tap.g.hpp"

namespace nested {

class Tap final : public gen::TapBase<Tap> {
public:
private:
    friend struct gen::TapBase<Tap>;
};

} // namespace nested
