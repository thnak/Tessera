// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_chain_tsx` fixture (ADR-124): the TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Runner.g.hpp"

namespace demo {

class Runner final : public gen::RunnerBase<Runner> {
private:
    friend struct gen::RunnerBase<Runner>;
};

} // namespace demo
