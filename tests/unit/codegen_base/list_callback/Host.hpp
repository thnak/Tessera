// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` component of the `codegen_list_callback` fixture (#1196): the
// parent whose list template binds one `Picker` per item with a handler that reads the loop names.

#pragma once

#include "Host.g.hpp"

namespace list_callback {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace list_callback
