// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Shell` slot fixture (ADR-040, ADR-131): tests/unit/slots_fixture.hpp
// is the TSX, tests/golden/codegen/slots/Shell.g.hpp the committed base. Never regenerated.

#pragma once

#include "Shell.g.hpp"

namespace slots {

class Shell final : public gen::ShellBase<Shell> {
public:
private:
    friend struct gen::ShellBase<Shell>;
};

} // namespace slots
