// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Box` component of the `codegen_context_handler` fixture. The TSX
// has only inline handlers, so there is nothing to define.

#pragma once

#include "Box.g.hpp"

namespace context_handler {

class Box final : public gen::BoxBase<Box> {
private:
    friend struct gen::BoxBase<Box>;
};

} // namespace context_handler
