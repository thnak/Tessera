// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_async_service_tsx` fixture (issue #1524): the TSX has only
// inline handlers and an inline async effect, so the class exists to be the `Self` the generated
// base is instantiated with.

#pragma once

#include "Loader.g.hpp"

namespace demo {

class Loader final : public gen::LoaderBase<Loader> {
private:
    friend struct gen::LoaderBase<Loader>;
};

} // namespace demo
