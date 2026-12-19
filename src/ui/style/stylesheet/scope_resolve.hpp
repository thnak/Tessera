// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <optional>
#include <vector>

namespace tessera::ui::style {

// Inside `@scope (<start>) [to (<end>)]`, `:scope` is the scope root, the nearest ancestor that
// matches `<start>` (ADR-141 section 2). The region filter already restricts the rule to that
// subtree, so `:scope` is rewritten to `:is(<start>)` of the innermost region, in the selector and
// in every nested `:is`/`:not`/`:where`/`:has` argument. It differs from the spec only when
// `<start>` also matches an element between the root and the subject; `:scope` outside an `@scope`
// is left alone (it matches the attachment root, else the tree root).
//
// Returns the rewritten list, or nullopt when nothing changed, so the common rule costs a scan and
// no copy.
[[nodiscard]] std::optional<SelectorList>
resolve_scope_pseudo(const SelectorList& selectors, const std::vector<ScopeRegion>& scopes);

} // namespace tessera::ui::style
