// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Nest` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Nest.g.hpp"

namespace demo {

class Nest final : public gen::NestBase<Nest> {
private:
    friend struct gen::NestBase<Nest>;
};

} // namespace demo
