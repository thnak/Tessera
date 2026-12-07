// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` component of the `codegen_list_scene_event` fixture (#1199):
// the parent whose list template binds a scene `onClick` that reads the loop names. The TSX has
// only inline handlers, so there is nothing to define.

#pragma once

#include "Host.g.hpp"

namespace list_scene_event {

class Host final : public gen::HostBase<Host> {
private:
    friend struct gen::HostBase<Host>;
};

} // namespace list_scene_event
