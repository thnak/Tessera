// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_i18n_tsx` fixture (issue #1046). The TSX has no `bind::`
// member, so the class only exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Greeter.g.hpp"

namespace demo {

class Greeter final : public gen::GreeterBase<Greeter> {
private:
    friend struct gen::GreeterBase<Greeter>;
};

} // namespace demo
