// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_service_tsx` fixture (issue #1524): the TSX has only
// inline handlers and an inline async effect, so the class exists to be the `Self` the generated
// base is instantiated with.

#pragma once

#include "Bare.g.hpp"

namespace demo {

class Bare final : public gen::BareBase<Bare> {
private:
    friend struct gen::BareBase<Bare>;
};

} // namespace demo
