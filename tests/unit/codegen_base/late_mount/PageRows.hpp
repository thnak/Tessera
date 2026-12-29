// SPDX-License-Identifier: MIT
//
// Developer-owned half of `PageRows` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "PageRows.g.hpp"

namespace demo {

class PageRows final : public gen::PageRowsBase<PageRows> {
private:
    friend struct gen::PageRowsBase<PageRows>;
};

} // namespace demo
