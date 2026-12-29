// SPDX-License-Identifier: MIT
//
// Developer-owned half of the `codegen_helpers` fixture (ADR-128). The TSX has only inline
// handlers, so the class exists to be the `Self` the generated base is instantiated with.

#pragma once

#include "Report.g.hpp"

namespace demo {

class Report final : public gen::ReportBase<Report> {
private:
    friend struct gen::ReportBase<Report>;
};

} // namespace demo
