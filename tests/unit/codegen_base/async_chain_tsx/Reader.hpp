// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_chain_tsx` fixture (ADR-124): the TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Reader.g.hpp"

namespace demo {

class Reader final : public gen::ReaderBase<Reader> {
private:
    friend struct gen::ReaderBase<Reader>;
};

} // namespace demo
