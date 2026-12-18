// SPDX-License-Identifier: MIT

// Developer-owned class of the Tour runtime fixture (issue #1616, ADR-040): the generated Tour
// base's Self type.

#pragma once

#include "Tour.g.hpp"

namespace tour_demo {

class Tour final : public gen::TourBase<Tour> {
private:
    friend struct gen::TourBase<Tour>;
};

} // namespace tour_demo
