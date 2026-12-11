// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Page` slot fixture (ADR-040, ADR-131): tests/unit/slots_fixture.hpp
// is the TSX, tests/golden/codegen/slots/Page.g.hpp the committed base. Never regenerated.

#pragma once

#include "Page.g.hpp"

namespace slots {

class Page final : public gen::PageBase<Page> {
public:
private:
    friend struct gen::PageBase<Page>;
};

} // namespace slots
