// SPDX-License-Identifier: MIT
//
// Developer-owned (ADR-040). EditorPlaceholder declares no `bind::` member, so its class has
// nothing to define.

#include "EditorPlaceholder.hpp"

namespace notes {

template struct gen::EditorPlaceholderBase<EditorPlaceholder>;

} // namespace notes
