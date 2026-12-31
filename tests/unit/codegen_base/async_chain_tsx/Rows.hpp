// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `Rows` component of the `codegen_async_chain_tsx` fixture (ADR-124):
// async handlers with a payload parameter and a list capture.

#pragma once

#include "Rows.g.hpp"

namespace demo {

class Rows final : public gen::RowsBase<Rows> {
private:
    friend struct gen::RowsBase<Rows>;
};

} // namespace demo
