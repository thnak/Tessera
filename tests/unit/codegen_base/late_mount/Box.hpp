// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Box` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Box.g.hpp"

namespace demo {

class Box final : public gen::BoxBase<Box> {
private:
    friend struct gen::BoxBase<Box>;
};

} // namespace demo
