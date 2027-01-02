// SPDX-License-Identifier: MIT
//
// CSS `overflow: auto|scroll` makes a box scroll: flag, content size, wheel and hit testing.

#include "tessera/app/host.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <utility>

int main() {
    using tessera::ui::Node;
    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".list { display: flex; flex-direction: column; height: 100px; overflow-y: auto; } "
        ".row { height: 40px; flex-shrink: 0; } .list.off { overflow-y: visible; } "
        ".list.sideways { overflow-y: visible; overflow-x: hidden; }");
    Node root(1);
    auto owned = std::make_unique<Node>(2);
    owned->set_class_name("list");
    Node* const list = owned.get();
    Node* last = nullptr;
    for (int i = 0; i < 10; ++i) {
        auto row = std::make_unique<Node>(10 + i);
        row->set_class_name("row");
        last = row.get();
        owned->add_child(std::move(row));
    }
    root.add_child(std::move(owned));
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;
    config.width = 200.0f;
    config.height = 300.0f;
    tessera::app::AppHost host(root, sheet, loop, config);
    (void)host.begin_frame(0.0);
    host.end_frame();

    int failures = 0;
    const auto expect = [&failures](bool ok, const char* message) {
        if (!ok) {
            tessera::testing::err() << "FAIL: " << message << "\n";
            ++failures;
        }
    };
    expect(list->scrollable_y() && list->scrollable_x(), "the other axis computes to auto");
    expect(list->content_height() == 400.0f, "the content is every row");
    expect(root.hit_test_deep(10.0f, 250.0f) == &root, "rows past the box are not hit");
    (void)tessera::ui::scroll_by(*list, 0.0f, 1000.0f);
    expect(list->scroll_y() == 300.0f, "it scrolls to the end");
    expect(root.hit_test_deep(10.0f, 90.0f) == last, "the last row is reachable");

    list->set_class_name("list off");
    (void)host.begin_frame(0.016);
    host.end_frame();
    expect(!list->scrollable_y() && !list->scrollable_x(), "visible turns scrolling off again");

    list->set_class_name("list sideways");
    (void)host.begin_frame(0.032);
    host.end_frame();
    expect(list->scrollable_y() && !list->scrollable_x(),
           "a visible axis beside a hidden one scrolls, as in a browser");
    return failures == 0 ? 0 : 1;
}
