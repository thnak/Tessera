// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Page` in the `codegen_late_mount` fixture: no `bind::` member.

#pragma once

#include "Page.g.hpp"

namespace demo {

class Page final : public gen::PageBase<Page> {
private:
    friend struct gen::PageBase<Page>;
};

} // namespace demo
