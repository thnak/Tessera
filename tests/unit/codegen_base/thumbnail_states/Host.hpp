// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` component of the `library_thumbnail_states` fixture.

#pragma once

#include "Host.g.hpp"

namespace thumbnail_states {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace thumbnail_states
