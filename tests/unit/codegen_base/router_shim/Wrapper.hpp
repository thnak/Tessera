// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Wrapper` intermediate of the `codegen_router_shim` fixture
// (issue #1187 item 2): it renders the outlet-context consumer below itself, so the layout's
// provider value must forward through it. The TSX has no `bind::` member, so the class only
// exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Wrapper.g.hpp"

namespace demo {

class Wrapper final : public gen::WrapperBase<Wrapper> {
private:
    friend struct gen::WrapperBase<Wrapper>;
};

} // namespace demo
