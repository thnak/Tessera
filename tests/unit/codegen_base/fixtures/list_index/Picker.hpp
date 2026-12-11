// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Picker` list indexing fixture (ADR-040, issue #1610):
// tests/unit/list_index_fixture.hpp is the TSX, tests/golden/codegen/list_index/Picker.g.hpp the
// committed base. Never regenerated.

#pragma once

#include "Picker.g.hpp"

namespace list_index {

class Picker final : public gen::PickerBase<Picker> {
public:
private:
    friend struct gen::PickerBase<Picker>;
};

} // namespace list_index
