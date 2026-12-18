// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `SlotHost` component of the `codegen_context_handler` fixture
// (#1612). The TSX has only inline handlers, so there is nothing to define.

#pragma once

#include "SlotHost.g.hpp"

namespace context_handler {

class SlotHost final : public gen::SlotHostBase<SlotHost> {
private:
    friend struct gen::SlotHostBase<SlotHost>;
};

} // namespace context_handler
