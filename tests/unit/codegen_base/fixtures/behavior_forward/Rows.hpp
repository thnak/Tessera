// SPDX-License-Identifier: MIT
//
// Developer-owned class of the behavior forwarding fixture (issue #1183, ADR-040): the class only
// names itself, the generated base is behavior_forward_tests' output. Never regenerated.

#pragma once

#include "Rows.g.hpp"

namespace behavior_forward {

class Rows final : public gen::RowsBase<Rows> {
public:
private:
    friend struct gen::RowsBase<Rows>;
};

} // namespace behavior_forward
