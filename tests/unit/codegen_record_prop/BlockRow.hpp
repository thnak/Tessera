// SPDX-License-Identifier: MIT
// Developer class of the `BlockRow` fixture (ADR-040, ADR-103, issue #1701): the mapped child
// whose record-typed `block` prop is written by Dash's per-item refresh. Developer code goes
// here; the base is regenerated wholesale.
#pragma once

#include "BlockRow.g.hpp"

namespace demo {

class BlockRow final : public gen::BlockRowBase<BlockRow> {
private:
    friend struct gen::BlockRowBase<BlockRow>;
};

} // namespace demo
