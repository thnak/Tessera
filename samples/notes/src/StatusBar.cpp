// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). StatusBar declares no `bind::` member, so its class has nothing to
// define.

#include "StatusBar.hpp"

namespace notes {

template struct gen::StatusBarBase<StatusBar>;

} // namespace notes
