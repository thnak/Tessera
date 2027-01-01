// SPDX-License-Identifier: MIT
// Developer class of `Map` for the `codegen_map` test (ADR-040).
#pragma once

#include "Map.g.hpp"

namespace demo {

class Map final : public gen::MapBase<Map> {
private:
    friend struct gen::MapBase<Map>;
};

} // namespace demo
