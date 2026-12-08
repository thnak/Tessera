// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Redirect` screen of the `codegen_router_shim` fixture (ADR-105): a
// `<Navigate>` that navigates when it mounts.

#pragma once

#include "Redirect.g.hpp"

namespace demo {

class Redirect final : public gen::RedirectBase<Redirect> {
private:
    friend struct gen::RedirectBase<Redirect>;
};

} // namespace demo
