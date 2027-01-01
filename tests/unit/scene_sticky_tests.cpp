// SPDX-License-Identifier: MIT
//
// `position: sticky` sideways, over hand-built boxes: the shift a scroller puts on a sticky box,
// what keeps it inside its containing block, and that paint order, hit testing and a relayout
// follow (issue #1909).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/sticky.hpp"

#include <cmath>
#include <initializer_list>
#include <map>
#include <memory>
#include <utility>

namespace {

using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scene_sticky: " << message << "\n";
    }
    return condition;
}

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

class StubStyles final : public tessera::ui::paint::StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

Node& add(Node& parent, NodeId id, float x, float width) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_bounds({x, 0, width, 40});
    return node;
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

// A 200 px scroller over a 500 px row: a start-pinned cell, a middle cell and an end-pinned cell,
// the pinned ones inside `display: contents` hosts (no box of their own).
bool pinned_cells() {
    Node root(1);
    root.set_bounds({0, 0, 400, 100});
    Node& scroller = add(root, 2, 0, 200);
    scroller.set_scrollable_x(true);
    scroller.set_content_size(500, 40);
    Node& row = add(scroller, 3, 0, 500);
    Node& start_host = add(row, 4, 0, 0);
    start_host.set_bounds({0, 0, 0, 0});
    Node& start = add(start_host, 5, 0, 100);
    Node& middle = add(row, 6, 100, 100);
    Node& end_host = add(row, 7, 0, 0);
    end_host.set_bounds({0, 0, 0, 0});
    Node& end = add(end_host, 8, 400, 100);

    StubStyles styles;
    styles.set(4, styled({{"display", "contents"}}));
    styles.set(7, styled({{"display", "contents"}}));
    styles.set(5, styled({{"position", "sticky"}, {"left", "0px"}}));
    styles.set(8, styled({{"position", "sticky"}, {"right", "0px"}}));
    (void)tessera::ui::paint::sync_scene_style(root, styles);

    bool ok = expect(near(start.world_bounds().x, 0), "the start cell is in place unscrolled") &&
              expect(near(end.world_bounds().x, 100), "the end cell is held at the right edge") &&
              expect(start.sticky() && start_host.sticky(),
                     "a sticky cell and its host stack above their siblings");

    (void)scroller.set_scroll_offset(150, 0);
    ok = expect(near(start.world_bounds().x, 0), "the start cell stays while scrolled") &&
         expect(near(middle.world_bounds().x, -50), "the middle cell moves") &&
         expect(near(end.world_bounds().x, 100), "the end cell stays while scrolled") &&
         expect(root.hit_test_deep(25, 20) == &start, "the stuck cell is hit over the middle") &&
         ok;

    // A relayout hands the node its flow box again; the shift survives it.
    start.set_bounds({0, 0, 100, 40});
    tessera::ui::sticky::update_under(root);
    ok = expect(near(start.bounds().x, 150), "a relayout keeps the cell stuck") && ok;

    (void)scroller.set_scroll_offset(300, 0);
    ok = expect(near(end.bounds().x, 400), "fully scrolled, the end cell is at its flow box") && ok;

    // The containing block (the row, not the empty host) ends the stickiness.
    row.set_bounds({0, 0, 150, 40});
    tessera::ui::sticky::update_under(root);
    ok = expect(near(start.bounds().x, 50), "a sticky box never leaves its containing block") && ok;

    styles.set(5, styled({{"position", "static"}, {"left", "0px"}}));
    (void)tessera::ui::paint::sync_scene_style(root, styles);
    return expect(near(start.bounds().x, 0) && !start.sticky() && !start_host.sticky(),
                  "unpinning restores the flow box and the stacking") &&
           ok;
}

} // namespace

int main() {
    return pinned_cells() ? 0 : 1;
}
