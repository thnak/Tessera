// SPDX-License-Identifier: MIT
// Developer class of `MapPage` for the `codegen_map` test (ADR-040).
#pragma once

#include "MapPage.g.hpp"

namespace demo {

class MapPage final : public gen::MapPageBase<MapPage> {
private:
    friend struct gen::MapPageBase<MapPage>;
};

} // namespace demo
