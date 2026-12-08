// SPDX-License-Identifier: MIT
// Developer class of the page of the `codegen_chart_record` test (ADR-040).
#pragma once

#include "ChartRecordPage.g.hpp"

namespace demo {

class ChartRecordPage final : public gen::ChartRecordPageBase<ChartRecordPage> {
private:
    friend struct gen::ChartRecordPageBase<ChartRecordPage>;
};

} // namespace demo
