// SPDX-License-Identifier: MIT

// Developer-owned class of the Tour runtime fixture (issue #1616, ADR-040): the demo page around
// the generated Tour base.

#pragma once

#include "TourDemo.g.hpp"

namespace tour_demo {

class TourDemo final : public gen::TourDemoBase<TourDemo> {
private:
    friend struct gen::TourDemoBase<TourDemo>;
};

} // namespace tour_demo
