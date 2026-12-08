// SPDX-License-Identifier: MIT
// Developer class of `Chart` for the `codegen_chart_record` test (ADR-040): the options, series and
// type props are read through the generated accessors and handed to `chart_spec_from_records`.
#pragma once

#include "Chart.g.hpp"

namespace demo {

class Chart final : public gen::ChartBase<Chart> {
private:
    friend struct gen::ChartBase<Chart>;
};

} // namespace demo
