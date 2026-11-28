// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` component of the `library_range_controlled` fixture (#1069).

#pragma once

#include "Host.g.hpp"

namespace range_controlled {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace range_controlled
