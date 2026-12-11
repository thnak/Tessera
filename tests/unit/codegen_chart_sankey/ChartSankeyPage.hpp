// SPDX-License-Identifier: MIT
// Developer class of the page for the `codegen_chart_sankey` test (ADR-040).
#pragma once

#include "ChartSankeyPage.g.hpp"

namespace demo {

class ChartSankeyPage final : public gen::ChartSankeyPageBase<ChartSankeyPage> {
private:
    friend struct gen::ChartSankeyPageBase<ChartSankeyPage>;
};

} // namespace demo
