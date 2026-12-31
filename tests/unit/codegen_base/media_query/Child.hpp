// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Child` in the `codegen_media_query` fixture: no `bind::` member.

#pragma once

#include "Child.g.hpp"

namespace demo {

class Child final : public gen::ChildBase<Child> {
private:
    friend struct gen::ChildBase<Child>;
};

} // namespace demo
