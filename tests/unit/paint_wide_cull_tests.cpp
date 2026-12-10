// SPDX-License-Identifier: MIT

// The wide parent's vertical index and the paint window it drives (src/ui/paint/
// paint_child_window.hpp). A parent with many rows used to read every row to cull it; now it
// binary-searches the rows that can reach the cull rectangle. The contract is that the pass is
// indistinguishable from the full walk: the reference here is the same scene with the window
// switched off (a parent that carries a paint payload is always walked in full).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <map>
#include <memory>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_wide_cull: " << message << "\n";
    }
    return condition;
}

class RedStyles final : public StyleProvider {
public:
    ComputedStyle compute(const Node& node) override {
        ComputedStyle style;
        if (node.id() != 1) {
            style.set("background-color", "red");
        }
        return style;
    }
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color&) override {
        rects.push_back(rect);
    }
    void fill_rounded_rect(const Rect& rect, const Color&, float) override {
        rects.push_back(rect);
    }
    void fill_rounded_ring(const Rect& rect, const Color&, float, float) override {
        rects.push_back(rect);
    }
    std::vector<Rect> rects;
};

bool same(const std::vector<Rect>& lhs, const std::vector<Rect>& rhs) {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t index = 0; index < lhs.size(); ++index) {
        if (lhs[index].x != rhs[index].x || lhs[index].y != rhs[index].y ||
            lhs[index].width != rhs[index].width || lhs[index].height != rhs[index].height) {
            return false;
        }
    }
    return true;
}

// A parent of `count` rows, each 100x20 at y = index * 20. `walked_in_full` gives the parent an
// empty text payload, which turns the window off without changing what is painted.
struct Table {
    Node root{1};
    std::vector<Node*> rows;

    explicit Table(int count, bool walked_in_full = false) {
        root.set_bounds({0, 0, 100, static_cast<float>(count) * 20.0f});
        if (walked_in_full) {
            PaintData data;
            data.kind = PaintKind::Text;
            root.set_paint_data(data);
        }
        for (int index = 0; index < count; ++index) {
            auto row = std::make_unique<Node>(static_cast<NodeId>(index + 2));
            row->set_bounds({0, static_cast<float>(index) * 20.0f, 100, 20});
            rows.push_back(&root.add_child(std::move(row)));
        }
    }
};

struct Painted {
    std::vector<Rect> rects;
    PaintStats stats;
};

Painted paint(Table& table, const Rect& cull) {
    RedStyles styles;
    RecordingSink sink;
    PaintContext context;
    context.cull = cull;
    Painted result;
    result.stats = paint_scene(table.root, styles, sink, context);
    result.rects = std::move(sink.rects);
    return result;
}

bool agrees(const Painted& wide, const Painted& full, const char* what) {
    return expect(same(wide.rects, full.rects), what) &&
           expect(wide.stats.culled_nodes == full.stats.culled_nodes, what) &&
           expect(wide.stats.culled_subtrees == full.stats.culled_subtrees, what);
}

// The same cull windows over a wide table and over the same table walked in full.
bool windows_match_the_full_walk() {
    for (const Rect cull :
         {Rect{0, 0, 100, 100}, Rect{0, 2000, 100, 100}, Rect{0, 7990, 100, 40},
          Rect{0, 99999, 100, 100}, Rect{0, -500, 100, 510}, Rect{50, 1234.5f, 10, 3}}) {
        Table wide(400);
        Table full(400, true);
        const Painted a = paint(wide, cull);
        const Painted b = paint(full, cull);
        if (!agrees(a, b, "a wide table paints what the full walk paints")) {
            return false;
        }
    }
    return true;
}

// A window in the middle skips the rows around it: culled counts the rest of the table, and the
// index the window came from exists only while the rows are ordered, unstacked and rendered.
bool the_window_skips_the_rest() {
    Table table(400);
    const Painted painted = paint(table, Rect{0, 2000, 100, 100});
    tessera::ui::WideChildren wide;
    const bool indexed = table.root.wide_children(wide) && wide.has_y_index();
    table.rows[5]->set_z_index(2);
    (void)paint(table, Rect{0, 2000, 100, 100});
    const bool dropped = table.root.wide_children(wide) && !wide.has_y_index();
    return expect(indexed, "a table of ordered rows builds the vertical index") &&
           expect(dropped, "a stacked row drops it") &&
           expect(painted.stats.culled_nodes >= 390, "almost every row is culled") &&
           expect(!painted.rects.empty(), "the window's rows are painted");
}

// Every mutation that moves a row rebuilds the index: a moved row is painted where it now is.
bool mutations_rebuild_the_index() {
    const Rect cull{0, 2000, 100, 100};
    Table wide(400);
    Table full(400, true);
    (void)paint(wide, cull);
    (void)paint(full, cull);
    // Move one row far into the window, then remove another and insert a new one.
    wide.rows[10]->set_bounds({0, 2040, 100, 20});
    full.rows[10]->set_bounds({0, 2040, 100, 20});
    if (!agrees(paint(wide, cull), paint(full, cull), "a row moved into the window is painted")) {
        return false;
    }
    (void)wide.root.remove_child(*wide.rows[150]);
    (void)full.root.remove_child(*full.rows[150]);
    auto extra_a = std::make_unique<Node>(9000);
    extra_a->set_bounds({0, 2060, 100, 20});
    auto extra_b = std::make_unique<Node>(9000);
    extra_b->set_bounds({0, 2060, 100, 20});
    wide.root.insert_child(120, std::move(extra_a));
    full.root.insert_child(120, std::move(extra_b));
    return agrees(paint(wide, cull), paint(full, cull), "an inserted row is painted");
}

// Rows that break the index's assumptions fall back to the full walk, which stays correct.
bool unordered_or_stacked_rows_fall_back() {
    const Rect cull{0, 2000, 100, 100};
    Table wide(400);
    Table full(400, true);
    wide.rows[200]->set_z_index(3);
    full.rows[200]->set_z_index(3);
    if (!agrees(paint(wide, cull), paint(full, cull), "a stacked row disables the window")) {
        return false;
    }
    wide.rows[200]->set_z_index(0);
    full.rows[200]->set_z_index(0);
    wide.rows[300]->set_bounds({0, 10, 100, 20}); // out of order
    full.rows[300]->set_bounds({0, 10, 100, 20});
    if (!agrees(paint(wide, cull), paint(full, cull), "an out-of-order row disables the window")) {
        return false;
    }
    wide.rows[300]->set_bounds({0, 6000, 100, 20});
    full.rows[300]->set_bounds({0, 6000, 100, 20});
    wide.rows[50]->set_visible(false);
    full.rows[50]->set_visible(false);
    return agrees(paint(wide, cull), paint(full, cull), "a hidden row disables the window");
}

// One row whose text layout has not proved fits has no bounded box. It is pinned (visited every
// frame, as before) and the other rows are still culled by the window.
bool an_unbounded_row_is_pinned_not_fatal() {
    const Rect cull{0, 2000, 100, 100};
    Table wide(400);
    Table full(400, true);
    for (Table* table : {&wide, &full}) {
        auto text = std::make_unique<Node>(8000);
        text->set_bounds({0, 0, 100, 20});
        PaintData data;
        data.kind = PaintKind::Text;
        data.text = "a run layout has not proved fits";
        text->set_paint_data(data);
        table->rows[12]->add_child(std::move(text));
    }
    const Painted a = paint(wide, cull);
    tessera::ui::WideChildren view;
    const bool pinned = wide.root.wide_children(view) && view.has_y_index() &&
                        view.pinned.size() == 1 && view.pinned[0] == 12;
    return expect(pinned, "the unbounded row is pinned and the index stays") &&
           agrees(a, paint(full, cull), "a pinned row changes nothing that is painted") &&
           expect(a.stats.culled_nodes >= 390, "the rest of the table is still culled");
}

} // namespace

int main() {
    if (!an_unbounded_row_is_pinned_not_fatal()) {
        return 5;
    }
    if (!windows_match_the_full_walk()) {
        return 1;
    }
    if (!the_window_skips_the_rest()) {
        return 2;
    }
    if (!mutations_rebuild_the_index()) {
        return 3;
    }
    if (!unordered_or_stacked_rows_fall_back()) {
        return 4;
    }
    return 0;
}
