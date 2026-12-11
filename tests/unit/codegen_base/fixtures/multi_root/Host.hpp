// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Host` multi-root fixture (ADR-040, ADR-132):
// tests/unit/multi_root_fixture.hpp is the TSX, tests/golden/codegen/multi_root/Host.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Host.g.hpp"

namespace multi_root {

class Host final : public gen::HostBase<Host> {
public:
private:
    friend struct gen::HostBase<Host>;
};

} // namespace multi_root
