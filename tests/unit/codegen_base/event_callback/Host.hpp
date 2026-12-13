// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` component of the `codegen_event_callback` fixture (#1728):
// the parent whose annotated arrows bind the `Pad` event callbacks.

#pragma once

#include "Host.g.hpp"

namespace event_callback {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace event_callback
