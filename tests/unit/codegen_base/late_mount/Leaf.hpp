// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Leaf` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Leaf.g.hpp"

namespace demo {

class Leaf final : public gen::LeafBase<Leaf> {
private:
    friend struct gen::LeafBase<Leaf>;
};

} // namespace demo
