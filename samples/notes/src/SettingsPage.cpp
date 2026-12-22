// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). SettingsPage declares no `bind::` member, so its class has nothing to
// define.

#include "SettingsPage.hpp"

namespace notes {

template struct gen::SettingsPageBase<SettingsPage>;

} // namespace notes
