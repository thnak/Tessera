// SPDX-License-Identifier: MIT
//
// Link audit, one behavior hook (issue #1559, docs/design/hook-cost-ledger.md section 4): a
// generated component using `usePressFeedback`, linked against the scene and behavior engines.
// `scripts/check_hook_link.py` inspects its symbol table: only the press_feedback behavior may be
// linked (not the other fifteen, and not the name registry or its string overloads).

#include "Press.g.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

namespace {

class Press final : public hook_link::gen::PressBase<Press> {
    friend struct hook_link::gen::PressBase<Press>;
};

} // namespace

int main() {
    tessera::ui::Node parent(1);
    Press component;
    component.build(parent);
    tessera::ui::InputRouter router;
    component.attach_behaviors(router);
    component.detach_behaviors();
    return 0;
}
