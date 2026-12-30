// SPDX-License-Identifier: MIT
//
// Developer-owned half of `Counter` in the `codegen_nested_list` fixture.

#pragma once

#include "Counter.g.hpp"

namespace demo {

class Counter final : public gen::CounterBase<Counter> {
private:
    friend struct gen::CounterBase<Counter>;
};

} // namespace demo
