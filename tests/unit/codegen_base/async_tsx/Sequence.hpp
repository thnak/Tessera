// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_tsx` fixture (ADR-104 decision 2, issue #1524). The
// TSX has only inline handlers and an inline async effect, so there is no `bind::` member to
// define: the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Sequence.g.hpp"

namespace demo {

class Sequence final : public gen::SequenceBase<Sequence> {
private:
    friend struct gen::SequenceBase<Sequence>;
};

} // namespace demo
