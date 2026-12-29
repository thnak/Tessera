// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Branches` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Branches.g.hpp"

namespace demo {

class Branches final : public gen::BranchesBase<Branches> {
private:
    friend struct gen::BranchesBase<Branches>;
};

} // namespace demo
