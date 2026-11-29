// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Shell` root of the `codegen_router_shim` fixture (issue #1118).
// The generated `Shell.g.hpp` includes `Frame.hpp` for the layout it instantiates.

#pragma once

#include "Shell.g.hpp"

namespace demo {

class Shell final : public gen::ShellBase<Shell> {
private:
    friend struct gen::ShellBase<Shell>;
};

} // namespace demo
