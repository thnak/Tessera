// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Mid` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Mid.g.hpp"

namespace demo {

class Mid final : public gen::MidBase<Mid> {
private:
    friend struct gen::MidBase<Mid>;
};

} // namespace demo
