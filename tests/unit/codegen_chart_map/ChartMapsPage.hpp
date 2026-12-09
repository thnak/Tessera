// SPDX-License-Identifier: MIT
// Developer class of the page of the `codegen_chart_map` test (ADR-040).
#pragma once

#include "ChartMapsPage.g.hpp"

namespace demo {

class ChartMapsPage final : public gen::ChartMapsPageBase<ChartMapsPage> {
private:
    friend struct gen::ChartMapsPageBase<ChartMapsPage>;
};

} // namespace demo
