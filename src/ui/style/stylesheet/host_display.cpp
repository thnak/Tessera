// SPDX-License-Identifier: MIT

// The component-host `display: contents` default (issue #1237, ADR-136): its own translation
// unit, beside the cascade it feeds, so compiled_stylesheet.cpp stays under the source-size gate
// (the default's declaration lives here; the call sites stay there).

#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <vector>

namespace tessera::ui::style {

void CompiledStyleSheet::add_host_display(const StyleNode& node, CascadeTable& cascade) const {
    // A component host has no box of its own: `display: contents` by default (ADR-136), at
    // user-agent origin below every author declaration, so a sheet may give a host a real box
    // back, and an inline declaration wins the same way. It is not a rule and cannot be matched,
    // so it never appears in the selector index; `compute` keys it into the memo with a sentinel.
    if (!node.component_host) {
        return;
    }
    const std::vector<Declaration> host_display = {Declaration{"display", "contents", false, 0}};
    std::uint64_t source_order = 0;
    cascade.add_declarations(host_display, Origin::UserAgent, Specificity{}, source_order,
                             kUnlayeredLayer);
}

} // namespace tessera::ui::style
