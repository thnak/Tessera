// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior forwarding fixture (issue #1183, ADR-040): the Button
// composes the library Spinner while `loading`, so this class only names itself. Never regenerated.

#pragma once

#include "Spinner.g.hpp"

namespace behavior_forward {

class Spinner final : public gen::SpinnerBase<Spinner> {
public:
private:
    friend struct gen::SpinnerBase<Spinner>;
};

} // namespace behavior_forward
