// SPDX-License-Identifier: MIT
//
// `overflow: hidden` clips hit testing as it clips paint: a child scaled or placed past its
// parent's box receives nothing there.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <utility>

int main() {
    using tessera::ui::Node;
    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".frame { overflow: hidden; } .open { overflow: visible; }");
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 400.0f, 400.0f});
    auto owned = std::make_unique<Node>(2);
    owned->set_class_name("frame");
    owned->set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    auto large = std::make_unique<Node>(3);
    large->set_bounds({-50.0f, -50.0f, 300.0f, 300.0f});
    Node* const child = large.get();
    owned->add_child(std::move(large));
    Node* const frame = owned.get();
    root.add_child(std::move(owned));
    tessera::ui::style::SceneStyleTree tree(root);
    tessera::ui::paint::SceneStyleProvider styles(sheet, tree);
    (void)tessera::ui::paint::sync_scene_style(root, styles);

    int failures = 0;
    const auto expect = [&failures](bool ok, const char* message) {
        if (!ok) {
            tessera::testing::err() << "FAIL: " << message << "\n";
            ++failures;
        }
    };
    expect(root.hit_test_deep(50.0f, 50.0f) == child, "inside the frame the child is hit");
    expect(root.hit_test_deep(150.0f, 150.0f) == &root, "outside the frame the child is clipped");

    frame->set_class_name("open");
    tessera::ui::style::SceneStyleTree changed(root);
    tessera::ui::paint::SceneStyleProvider restyled(sheet, changed);
    (void)tessera::ui::paint::sync_scene_style(root, restyled);
    expect(root.hit_test_deep(150.0f, 150.0f) == child, "a visible overflow is hit again");
    return failures == 0 ? 0 : 1;
}
