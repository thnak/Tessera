// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). ListRow declares no `bind::` member, so its class has nothing to
// define.

#include "ListRow.hpp"

namespace notes {

template struct gen::ListRowBase<ListRow>;

} // namespace notes
