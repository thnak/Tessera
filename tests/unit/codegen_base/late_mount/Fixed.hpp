// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Fixed` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Fixed.g.hpp"

namespace demo {

class Fixed final : public gen::FixedBase<Fixed> {
private:
    friend struct gen::FixedBase<Fixed>;
};

} // namespace demo
