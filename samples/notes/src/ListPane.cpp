// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). ListPane declares no `bind::` member, so its class has nothing to
// define.

#include "ListPane.hpp"

namespace notes {

template struct gen::ListPaneBase<ListPane>;

} // namespace notes
