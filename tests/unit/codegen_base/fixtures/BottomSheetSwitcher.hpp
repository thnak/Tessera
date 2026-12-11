// SPDX-License-Identifier: MIT
//
// Developer-owned class of the BottomSheetSwitcher runtime fixture (FR3): the two-panel switcher
// page's bases come from `library_bottomsheet_switcher_lowering_tests --write`; this class is never
// regenerated (ADR-040).

#pragma once

#include "BottomSheetSwitcher.g.hpp"

namespace bottomsheet_switcher_demo {

class BottomSheetSwitcher final : public gen::BottomSheetSwitcherBase<BottomSheetSwitcher> {
public:
private:
    friend struct gen::BottomSheetSwitcherBase<BottomSheetSwitcher>;
};

} // namespace bottomsheet_switcher_demo
