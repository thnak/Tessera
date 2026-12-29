// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Infer` component of the `codegen_scalar_callback` fixture:
// the parent whose arrows leave the parameter types to the callee.

#pragma once

#include "Infer.g.hpp"

namespace scalar_callback {

class Infer final : public gen::InferBase<Infer> {
private:
    friend struct gen::InferBase<Infer>;
};

} // namespace scalar_callback
