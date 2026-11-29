// SPDX-License-Identifier: MIT
//
// Developer-owned class of the nested-behavior fixture (ADR-040). Never regenerated.

#pragma once

#include "TapHost.g.hpp"

namespace nested {

class TapHost final : public gen::TapHostBase<TapHost> {
public:
    [[nodiscard]] bool tap_pressed() const {
        return child_2().beh_press_pressed();
    }

private:
    friend struct gen::TapHostBase<TapHost>;
};

} // namespace nested
