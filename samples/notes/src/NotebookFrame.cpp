// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). NotebookFrame declares no `bind::` member, so its class has nothing to
// define.

#include "NotebookFrame.hpp"

namespace notes {

template struct gen::NotebookFrameBase<NotebookFrame>;

} // namespace notes
