// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). Shell declares no `bind::` member, so its class has nothing to define.

#include "Shell.hpp"

namespace notes {

template struct gen::ShellBase<Shell>;

} // namespace notes
