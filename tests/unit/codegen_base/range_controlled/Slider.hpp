// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Slider` primitive in the `library_range_controlled` fixture (#1072).
// The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "Slider.g.hpp"

namespace range_controlled {

class Slider final : public gen::SliderBase<Slider> {
private:
    friend struct gen::SliderBase<Slider>;
};

} // namespace range_controlled
