// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library Icon fixture (issue #530, ADR-040): the Button composes the
// library Spinner while `loading`, so this class only names itself. Never regenerated.

#pragma once

#include "Spinner.g.hpp"

namespace icon_demo {

class Spinner final : public gen::SpinnerBase<Spinner> {
public:
private:
    friend struct gen::SpinnerBase<Spinner>;
};

} // namespace icon_demo
