// SPDX-License-Identifier: MIT

// Developer-owned class of the Tour runtime fixture (issue #1616, ADR-040): the generated
// Spinner base's Self type.

#pragma once

#include "Spinner.g.hpp"

namespace tour_demo {

class Spinner final : public gen::SpinnerBase<Spinner> {
private:
    friend struct gen::SpinnerBase<Spinner>;
};

} // namespace tour_demo
