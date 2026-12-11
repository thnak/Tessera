// SPDX-License-Identifier: MIT
// Developer class of `SankeyChart` for the `codegen_chart_sankey` test (ADR-040).
#pragma once

#include "SankeyChart.g.hpp"

namespace demo {

class SankeyChart final : public gen::SankeyChartBase<SankeyChart> {
private:
    friend struct gen::SankeyChartBase<SankeyChart>;
};

} // namespace demo
