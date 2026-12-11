// SPDX-License-Identifier: MIT
// Developer class of `Chart` for the `codegen_chart_sankey` test (ADR-040).
#pragma once

#include "Chart.g.hpp"

namespace demo {

class Chart final : public gen::ChartBase<Chart> {
private:
    friend struct gen::ChartBase<Chart>;
};

} // namespace demo
