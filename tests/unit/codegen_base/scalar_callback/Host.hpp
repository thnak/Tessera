// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` component of the `codegen_scalar_callback` fixture (#1069):
// the parent whose typed arrows bind the `Stepper` callbacks.

#pragma once

#include "Host.g.hpp"

namespace scalar_callback {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace scalar_callback
