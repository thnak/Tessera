// SPDX-License-Identifier: MIT

// The size baseline of docs/design/genui-spike.md: an app that already links the UI runtime a host
// of generated UI has (scene graph, stylesheet engine, Yoga layout, the snapshot walk) and nothing
// of the TSX front end. It is a measurement fixture, never run in CI.

#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/automation/snapshot_json.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdio>
#include <memory>
#include <string>

int main(int argc, char** argv) {
    namespace ui = tessera::ui;
    const std::string css = argc > 1 ? argv[1] : "View { display: flex; }";
    const ui::style::CompiledStyleSheet sheet = ui::style::compile_stylesheet(css);
    ui::Node root(1);
    root.add_child(std::make_unique<ui::Node>(2));
    ui::layout::LayoutEngine engine;
    ui::layout::LayoutInput input;
    input.id = 1;
    ui::layout::LayoutInput child;
    child.id = 2;
    input.children.push_back(std::move(child));
    const ui::layout::LayoutResult result = engine.layout(input, ui::layout::LayoutViewport{});
    (void)ui::layout::apply_layout(result, root);
    auto snapshot = ui::automation::snapshot_scene(root);
    std::printf("%zu %s\n", sheet.rules().size(),
                snapshot ? ui::automation::snapshot_to_json(*snapshot).c_str() : "");
    return 0;
}
