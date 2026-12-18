// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_service_tsx` fixture (issue #1524): the TSX has only
// inline handlers and an inline async effect, so the class exists to be the `Self` the generated
// base is instantiated with.

#pragma once

#include "Fallback.g.hpp"

namespace demo {

class Fallback final : public gen::FallbackBase<Fallback> {
private:
    friend struct gen::FallbackBase<Fallback>;
};

} // namespace demo
