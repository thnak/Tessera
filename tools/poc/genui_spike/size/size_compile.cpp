// SPDX-License-Identifier: MIT

// Baseline plus the front end only: parse, analyse, lower, identity (TSX text to shared IR), with
// no evaluator and no scene build.

#include "genui_compile.hpp"
#include "genui_fixtures.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdio>
#include <memory>
#include <string>

int main(int argc, char** argv) {
    namespace ui = tessera::ui;
    namespace gs = tessera::genui_spike;
    const std::string text = argc > 1 ? argv[1] : "";
    const ui::style::CompiledStyleSheet sheet =
        ui::style::compile_stylesheet("View { display: flex; }");
    ui::Node root(1);
    ui::layout::LayoutEngine engine;
    ui::layout::LayoutInput input;
    input.id = 1;
    const auto result = engine.layout(input, ui::layout::LayoutViewport{});
    auto unit = gs::compile(text, gs::PackageSources{}, gs::CompileOptions{});
    std::printf("%zu %zu %d\n", sheet.rules().size(), result.boxes.size(), unit ? 1 : 0);
    return 0;
}
