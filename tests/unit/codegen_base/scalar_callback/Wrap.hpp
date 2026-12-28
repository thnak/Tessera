// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Wrap` component of the `codegen_scalar_callback` fixture (#1069):
// hands its string callback on to `Stepper`.

#pragma once

#include "Wrap.g.hpp"

namespace scalar_callback {

class Wrap final : public gen::WrapBase<Wrap> {
private:
    friend struct gen::WrapBase<Wrap>;
};

} // namespace scalar_callback
