// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Late` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Late.g.hpp"

namespace demo {

class Late final : public gen::LateBase<Late> {
private:
    friend struct gen::LateBase<Late>;
};

} // namespace demo
