// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_chain_tsx` fixture (ADR-124): the TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Saver.g.hpp"

namespace demo {

class Saver final : public gen::SaverBase<Saver> {
private:
    friend struct gen::SaverBase<Saver>;
};

} // namespace demo
