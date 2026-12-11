// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Wrap` slot fixture (ADR-040, ADR-131): tests/unit/slots_fixture.hpp
// is the TSX, tests/golden/codegen/slots/Wrap.g.hpp the committed base. Never regenerated.

#pragma once

#include "Wrap.g.hpp"

namespace slots {

class Wrap final : public gen::WrapBase<Wrap> {
public:
private:
    friend struct gen::WrapBase<Wrap>;
};

} // namespace slots
