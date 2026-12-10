// SPDX-License-Identifier: MIT
//
// Collapsed table borders (issue #1066, docs/design/table-layout.md section 4): with
// `border-collapse: collapse` the table paints the resolved grid lines after its cells, so the
// wider of two facing borders is what shows, and the cells' own borders are not painted a second
// time.

#include "cpu_paint_sink.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace {

namespace rhi = tessera::rendering::rhi;

using tessera::poc::batched2d::CpuPaintSink;
using tessera::rendering::software::CpuCanvas;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

constexpr std::uint32_t kWidth = 60;
constexpr std::uint32_t kHeight = 30;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "table_collapsed_border_paint: " << message << "\n";
    }
    return condition;
}

class StubStyles final : public StyleProvider {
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

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

ComputedStyle bordered(const char* display, const char* collapse, const char* width,
                       const char* color, const char* border_style = "solid") {
    ComputedStyle style = styled({{"display", display}, {"border-collapse", collapse}});
    for (const char* side : {"top", "right", "bottom", "left"}) {
        const std::string prefix = std::string("border-") + side;
        style.set(prefix + "-width", width);
        style.set(prefix + "-style", border_style);
        style.set(prefix + "-color", color);
    }
    return style;
}

void clear_tree(Node& node) {
    node.clear_dirty(Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

// table(1) at (2,2) 42x22, row(2), cell A(3) at 0,0 22x22 with a 4px red border, cell B(4) at 20,0
// 22x22 with a 2px blue border (the layout overlaps facing borders by the narrower width).
struct Scene {
    Node table{1};
    StubStyles styles;
    CpuCanvas canvas{kWidth, kHeight};
    PaintStats stats;

    Scene(const char* collapse, const char* table_color = "#000000", const char* b_style = "solid",
          const char* row_border = nullptr, bool only_left_hidden = false) {
        table.set_bounds({2.0f, 2.0f, 42.0f, 22.0f});
        auto row = std::make_unique<Node>(2);
        row->set_bounds({0.0f, 0.0f, 42.0f, 22.0f});
        auto a = std::make_unique<Node>(3);
        a->set_bounds({0.0f, 0.0f, 22.0f, 22.0f});
        auto b = std::make_unique<Node>(4);
        b->set_bounds({20.0f, 0.0f, 22.0f, 22.0f});
        row->add_child(std::move(a));
        row->add_child(std::move(b));
        table.add_child(std::move(row));
        styles.set(1, bordered("table", collapse, "1px", table_color));
        ComputedStyle row_style = styled({{"display", "table-row"}});
        if (row_border != nullptr) {
            row_style = bordered("table-row", collapse, "3px", row_border);
        }
        styles.set(2, std::move(row_style));
        styles.set(3, bordered("table-cell", collapse, "4px", "#ff0000"));
        ComputedStyle b_computed = bordered("table-cell", collapse, "2px", "#0000ff", b_style);
        if (only_left_hidden) {
            b_computed.set("border-left-style", "hidden");
        }
        styles.set(4, std::move(b_computed));
        clear_tree(table);
        canvas.clear({1.0f, 1.0f, 1.0f, 1.0f});
        CpuPaintSink sink(canvas);
        stats = paint_scene(table, styles, sink, PaintContext{});
    }

    [[nodiscard]] bool is(std::uint32_t x, std::uint32_t y, int red, int green, int blue) const {
        const std::size_t at = (static_cast<std::size_t>(y) * kWidth + x) * 4;
        const auto pixels = canvas.pixels();
        const auto near = [](int lhs, int rhs) { return lhs - rhs <= 2 && rhs - lhs <= 2; };
        return near(pixels[at], red) && near(pixels[at + 1], green) && near(pixels[at + 2], blue);
    }
};

bool wider_border_wins() {
    const Scene collapsed("collapse");
    // x 22..24 is B's left border laid over A's right border (x 20..24): A is wider, so red.
    bool ok = expect(collapsed.is(23, 12, 255, 0, 0), "the wider facing border shows") &&
              expect(collapsed.is(21, 12, 255, 0, 0), "and so does the part B does not reach") &&
              expect(collapsed.is(30, 12, 255, 255, 255), "a cell interior is untouched") &&
              // B's right border (x 42..44, 2px) beats the table's own 1px border.
              expect(collapsed.is(43, 12, 0, 0, 255), "a cell beats the table edge when wider");
    // Without collapse each box paints its own border: B is painted after A and covers it.
    const Scene separate("separate");
    return ok && expect(separate.is(23, 12, 0, 0, 255), "separate borders paint in order");
}

bool table_edge_and_style() {
    // A cell border covers the table's own edge, and a dotted style does not beat a wider width.
    const Scene solid_table("collapse", "#00ff00");
    bool ok = expect(solid_table.is(10, 3, 255, 0, 0), "cell border over the table's, top edge");
    const Scene dotted("collapse", "#00ff00", "dotted");
    ok = expect(dotted.is(23, 12, 255, 0, 0), "the wider border still wins over any style") && ok;
    return ok;
}

bool painted_once() {
    const Scene collapsed("collapse");
    const Scene separate("separate");
    // 3 boxes x 4 edges; collapse paints the survivors only, never more than the separate model.
    return expect(collapsed.stats.borders > 0, "the table paints borders") &&
           expect(collapsed.stats.borders <= separate.stats.borders,
                  "resolved lines are not painted twice");
}

// `border-style: hidden` on one side suppresses the whole boundary, whatever the other side draws.
bool hidden_suppresses_boundary() {
    const Scene hidden("collapse", "#000000", "hidden");
    const Scene shown("collapse");
    // Hiding one side only (the shape `.cell { border-left-style: hidden }` gives) works the same.
    const Scene left_only("collapse", "#000000", "solid", nullptr, true);
    return expect(left_only.is(23, 12, 255, 255, 255), "one hidden side removes the boundary") &&
           expect(shown.is(23, 12, 255, 0, 0), "control: A's right border shows") &&
           expect(hidden.is(23, 12, 255, 255, 255),
                  "a hidden facing border removes the boundary") &&
           expect(hidden.is(21, 12, 255, 255, 255), "including the part B does not reach") &&
           expect(hidden.is(10, 3, 255, 0, 0), "borders away from the boundary stay");
}

// A row border takes part in the resolution: wider than the cell below it, it wins.
bool row_border_resolves() {
    const Scene plain("collapse");
    const Scene with_row("collapse", "#000000", "solid", "#00ff00");
    return expect(plain.is(35, 22, 0, 0, 255), "control: B's 2px bottom border shows") &&
           expect(with_row.is(35, 22, 0, 255, 0), "a 3px row border beats B's 2px cell border") &&
           expect(with_row.is(10, 22, 255, 0, 0), "a 4px cell border still beats the row");
}

// A column and a column group take part: a 3px col border beats the cell's 1px, and a 5px group
// border beats the col's.
bool column_borders_resolve() {
    Node table{1};
    table.set_bounds({2.0f, 2.0f, 30.0f, 22.0f});
    auto group = std::make_unique<Node>(5);
    group->set_bounds({0.0f, 0.0f, 30.0f, 22.0f});
    auto column = std::make_unique<Node>(6);
    column->set_bounds({0.0f, 0.0f, 30.0f, 22.0f});
    group->add_child(std::move(column));
    table.add_child(std::move(group));
    auto row = std::make_unique<Node>(2);
    row->set_bounds({0.0f, 0.0f, 30.0f, 22.0f});
    row->add_child(std::make_unique<Node>(3));
    row->children().front()->set_bounds({0.0f, 0.0f, 30.0f, 22.0f});
    table.add_child(std::move(row));
    StubStyles styles;
    styles.set(1, styled({{"display", "table"}, {"border-collapse", "collapse"}}));
    styles.set(2, styled({{"display", "table-row"}}));
    styles.set(3, bordered("table-cell", "collapse", "1px", "#ff0000"));
    ComputedStyle column_style =
        styled({{"display", "table-column"}, {"border-collapse", "collapse"}});
    column_style.set("border-left-width", "3px");
    column_style.set("border-left-style", "solid");
    column_style.set("border-left-color", "#00ff00");
    column_style.set("border-top-width", "3px");
    column_style.set("border-top-style", "solid");
    column_style.set("border-top-color", "#00ff00");
    styles.set(6, std::move(column_style));
    ComputedStyle group_style =
        styled({{"display", "table-column-group"}, {"border-collapse", "collapse"}});
    group_style.set("border-top-width", "5px");
    group_style.set("border-top-style", "solid");
    group_style.set("border-top-color", "#0000ff");
    styles.set(5, std::move(group_style));
    clear_tree(table);
    CpuCanvas canvas{kWidth, kHeight};
    canvas.clear({1.0f, 1.0f, 1.0f, 1.0f});
    CpuPaintSink sink(canvas);
    (void)paint_scene(table, styles, sink, PaintContext{});
    const auto is = [&](std::uint32_t x, std::uint32_t y, int red, int green, int blue) {
        const std::size_t at = (static_cast<std::size_t>(y) * kWidth + x) * 4;
        const auto pixels = canvas.pixels();
        const auto near = [](int lhs, int rhs) { return lhs - rhs <= 2 && rhs - lhs <= 2; };
        return near(pixels[at], red) && near(pixels[at + 1], green) && near(pixels[at + 2], blue);
    };
    return expect(is(3, 15, 0, 255, 0), "the col's left border beats the cell's") &&
           expect(is(20, 3, 0, 0, 255), "the group's wider top border beats the col's") &&
           expect(is(20, 22, 255, 255, 255) || is(20, 12, 255, 255, 255),
                  "the cell interior is untouched");
}

} // namespace

int main() {
    return wider_border_wins() && table_edge_and_style() && painted_once() &&
                   hidden_suppresses_boundary() && row_border_resolves() && column_borders_resolve()
               ? 0
               : 1;
}
