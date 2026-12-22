// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). TrashDetail declares no `bind::` member, so its class has nothing to
// define.

#include "TrashDetail.hpp"

namespace notes {

template struct gen::TrashDetailBase<TrashDetail>;

} // namespace notes
