// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Stepper` component of the `codegen_scalar_callback` fixture (#1069).
// The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "Stepper.g.hpp"

namespace scalar_callback {

class Stepper final : public gen::StepperBase<Stepper> {
private:
    friend struct gen::StepperBase<Stepper>;
};

} // namespace scalar_callback
