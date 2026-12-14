// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Nest` slot fixture (ADR-040, #1191): the caller that puts a list
// directly in the slot of a per-item `Frame` instance. Never regenerated.

#pragma once

#include "Nest.g.hpp"

namespace demo {

class Nest final : public gen::NestBase<Nest> {
public:
private:
    friend struct gen::NestBase<Nest>;
};

} // namespace demo
