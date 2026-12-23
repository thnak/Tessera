// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_service_tsx` fixture (issue #1524): the TSX uses
// `const pending = api.load(id); await pending`, so the class exists to be the `Self` the
// generated base is instantiated with.

#pragma once

#include "Chained.g.hpp"

namespace demo {

class Chained final : public gen::ChainedBase<Chained> {
private:
    friend struct gen::ChainedBase<Chained>;
};

} // namespace demo
