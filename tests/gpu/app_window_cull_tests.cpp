// SPDX-License-Identifier: MIT
//
// The window's presented frame culls the paint pass to the window (issue #1142). A presented frame
// repaints the whole target, but a node whose reach misses the window contributes no pixel, so a
// 400-row list in a 320x200 window must paint the visible rows only: the rest are skipped whole,
// each as one clipped subtree, without resolving a style. Before the window path set the cull rect
// every one of the 1200 nodes was painted on every frame (list1000: 19 ms a frame, 0.5 ms after).
// `runtime.cullDraws = false` is the escape hatch and paints everything. Skips when the platform
// has no window backend or presentation surface.

#include "tessera/app/host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::app::WindowHost;

constexpr int kRows = 400;
constexpr std::uint32_t kNodes = 1 + 1 + kRows * 2; // root, list, then a row and its label per row

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_cull: " << message << "\n";
    }
    return condition;
}

bool pump_until_presented(WindowHost& host) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        if (host.pump_once()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

// One presented frame of the list scene; returns false when the host is unavailable (skip).
struct Painted {
    bool available = false;
    bool presented = false;
    std::uint32_t nodes = 0;
    std::uint32_t culled_subtrees = 0;
};

Painted paint_list(bool cull_draws) {
    tessera::ui::Node root(1);
    auto list_ptr = std::make_unique<tessera::ui::Node>(2);
    tessera::ui::Node& list = root.add_child(std::move(list_ptr));
    list.set_element_kind("View");
    list.set_class_name("list");
    for (int index = 0; index < kRows; ++index) {
        auto row_ptr =
            std::make_unique<tessera::ui::Node>(static_cast<tessera::ui::NodeId>(10 + index * 2));
        tessera::ui::Node& row = list.add_child(std::move(row_ptr));
        row.set_element_kind("View");
        row.set_class_name("row");
        auto label_ptr =
            std::make_unique<tessera::ui::Node>(static_cast<tessera::ui::NodeId>(11 + index * 2));
        tessera::ui::Node& label = row.add_child(std::move(label_ptr));
        label.set_element_kind("Text");
        tessera::ui::PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = "Row " + std::to_string(index);
        label.set_paint_data(std::move(data));
    }

    tessera::app::WindowOptions options;
    options.title = "Tessera paint cull";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    options.runtime.cull_draws = cull_draws;

    // overflow-y keeps the list inside its 200 px box; each row is a clipped-by-the-list subtree.
    WindowHost host(root,
                    tessera::ui::style::compile_stylesheet(
                        ".list { width: 320px; height: 200px; overflow-y: scroll; display: flex;"
                        " flex-direction: column; }"
                        ".row { height: 20px; flex-shrink: 0; width: 320px; }"
                        "Text { font-size: 14px; }"),
                    options);
    Painted result;
    result.available = host.available();
    if (!result.available) {
        return result;
    }
    result.presented = pump_until_presented(host);
    result.nodes = host.stats().painted_nodes;
    result.culled_subtrees = host.stats().culled_subtrees;
    return result;
}

} // namespace

int main() {
    const Painted culled = paint_list(true);
    if (!culled.available) {
        tessera::testing::out()
            << "app_window_cull: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!expect(culled.presented, "the culled window presents a frame")) {
        return 1;
    }
    // 200 px of 20 px rows is 10 visible rows (11 with a partial one); each paints a row and a
    // label, plus the root and the list. Generously bounded: the point is "a few dozen, not 1200".
    if (!expect(culled.nodes > 0 && culled.nodes <= 80,
                "a presented frame paints the visible rows only") ||
        !expect(culled.culled_subtrees >= kRows - 20, "the off-screen rows are culled whole")) {
        tessera::testing::err() << "app_window_cull: painted " << culled.nodes
                                << ", culled subtrees " << culled.culled_subtrees << "\n";
        return 2;
    }

    const Painted everything = paint_list(false);
    if (!expect(everything.presented, "the unculled window presents a frame") ||
        !expect(everything.nodes == kNodes, "cullDraws=false paints every node") ||
        !expect(everything.culled_subtrees == 0, "cullDraws=false culls nothing")) {
        tessera::testing::err() << "app_window_cull: painted " << everything.nodes << " of "
                                << kNodes << "\n";
        return 3;
    }
    tessera::testing::out() << "app_window_cull: ok (painted " << culled.nodes << " of " << kNodes
                            << ")\n";
    return 0;
}
