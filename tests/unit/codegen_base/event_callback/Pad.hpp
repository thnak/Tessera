// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Pad` component of the `codegen_event_callback` fixture (#1728):
// the callee whose callback props carry event payload records.

#pragma once

#include "Pad.g.hpp"

namespace event_callback {

class Pad final : public gen::PadBase<Pad> {
private:
    friend struct gen::PadBase<Pad>;
};

} // namespace event_callback
