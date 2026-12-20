// SPDX-License-Identifier: MIT
//
// Link audit, app level (issue #1559 step 2, docs/design/hook-cost-ledger.md section 4): a minimal
// app built from the no-hook generated component, linked against the same engine archives a real
// window app links (`tessera_app`, `tessera_behavior`, the app framework's core and net/query
// modules). `scripts/check_hook_link.py` inspects its symbol table and link map: no behavior,
// mutation-port or query-layer object may be pulled in for a component that calls no hook.

#include "Plain.g.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

namespace {

class Plain final : public hook_link::gen::PlainBase<Plain> {
    friend struct hook_link::gen::PlainBase<Plain>;
};

} // namespace

int main() {
    tessera::ui::Node root(1);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet(""), loop);
    Plain component;
    component.build(root);
    (void)host.begin_frame(1.0 / 60.0);
    return 0;
}
