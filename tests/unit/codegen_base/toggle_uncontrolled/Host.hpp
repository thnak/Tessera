// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Host` in the `library_toggle_uncontrolled` fixture (#1048). The TSX has
// only inline handlers, so there is nothing to define.

#pragma once

#include "Host.g.hpp"

namespace toggle_uncontrolled {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace toggle_uncontrolled
