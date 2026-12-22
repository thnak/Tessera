// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). MdRun declares no `bind::` member, so its class has nothing to define.

#include "MdRun.hpp"

namespace notes {

template struct gen::MdRunBase<MdRun>;

} // namespace notes
