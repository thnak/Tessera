// SPDX-License-Identifier: MIT
//
// Developer-owned class of the library Spinner fixture (issue #240, ADR-040): the Button composes
// the library Spinner while `loading`, and the runtime test compiles the committed bases, so this
// class only names itself. Never regenerated.

#pragma once

#include "Spinner.g.hpp"

namespace button_demo {

class Spinner final : public gen::SpinnerBase<Spinner> {
public:
private:
    friend struct gen::SpinnerBase<Spinner>;
};

} // namespace button_demo
