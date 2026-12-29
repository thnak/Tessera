// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Deep` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Deep.g.hpp"

namespace demo {

class Deep final : public gen::DeepBase<Deep> {
private:
    friend struct gen::DeepBase<Deep>;
};

} // namespace demo
