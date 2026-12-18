// SPDX-License-Identifier: MIT
// Developer class of the SVG element contact-sheet fixture (issue #1159): the generated base and
// its synthesized asset bundle are produced at build time by `codegen_svg_tsx_emit` and painted by
// `svg_elements_golden_tests`.
#pragma once

#include "SvgSheet.g.hpp"
#include "svg_sheet_vector_assets.hpp"

namespace svg_sheet {

class SvgSheet final : public gen::SvgSheetBase<SvgSheet> {
private:
    friend struct gen::SvgSheetBase<SvgSheet>;
};

} // namespace svg_sheet
