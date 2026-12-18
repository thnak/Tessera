// SPDX-License-Identifier: MIT
//
// Link audit, no-hook baseline (issue #1559, docs/design/hook-cost-ledger.md section 4): a
// generated component that calls no hook, linked against the scene engine only. `scripts/
// check_hook_link.py` inspects its symbol table: it must define no `tessera::ui::behavior::`
// symbol at all.

#include "Plain.g.hpp"
#include "tessera/ui/scene/node.hpp"

namespace {

class Plain final : public hook_link::gen::PlainBase<Plain> {
    friend struct hook_link::gen::PlainBase<Plain>;
};

} // namespace

int main() {
    tessera::ui::Node parent(1);
    Plain component;
    component.build(parent);
    return 0;
}
