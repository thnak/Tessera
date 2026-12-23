// SPDX-License-Identifier: MIT
//
// A virtual list under the real frame loop (virtualization-v1.md section 6, scroll-and-gestures-v1
// section 6, issue #1861): the generated window owns the list's offset, so the row at the viewport
// top stays put while the window moves and while rows are inserted or removed above it.

#include "VirtualDemo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace testing = tessera::testing;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::vector<std::string> make_items(int first, int last) {
    std::vector<std::string> items;
    for (int index = first; index < last; ++index) {
        items.push_back("row-" + std::to_string(index));
    }
    return items;
}

// The row whose box holds the scrollport top, and how far below the top it starts.
struct Top {
    std::string text;
    float y = 0.0f;
};

Top top_row(const ui::Node& list) {
    for (const auto& row : list.children()) {
        const float y = row->bounds().y - list.scroll_y();
        if (y + row->bounds().height > 0.0f) {
            const ui::Node& label = *row->children()[0];
            return {label.paint_data().has_value() ? std::string(label.paint_data()->text) : "", y};
        }
    }
    return {};
}

struct Fixture {
    Fixture()
        : app(config()) {
        demo.set_items(make_items(0, 1000));
        app.mount(demo);
        app.build();
        app.advance(0.1);
        list = app.root().children()[0]->children()[1].get();
    }

    ~Fixture() {
        demo.unmount();
    }

    static testing::TestApp::Config config() {
        testing::TestApp::Config out;
        out.width = 320.0f;
        out.height = 800.0f;
        out.stylesheet = "VirtualList { display: flex; flex-direction: column; height: 300px; flex-shrink: 0; } "
                         "VirtualList > View { flex-shrink: 0; height: 32px; } "
                         "VirtualGrid { height: 100px; flex-shrink: 0; }";
        return out;
    }

    void settle() {
        for (int frame = 0; frame < 4; ++frame) {
            app.advance(0.016);
        }
    }

    // In steps within the realized window: the node's content is the window only, so a longer
    // jump clamps to it (virtualization-v1.md section 10).
    void scroll_by(float delta) {
        while (delta > 0.0f) {
            const float step = std::min(delta, 180.0f);
            (void)ui::scroll_by(*list, 0.0f, step);
            settle();
            delta -= step;
        }
    }

    vlist::VirtualDemo demo;
    testing::TestApp app;
    ui::Node* list = nullptr;
};

// Every step moves the content by exactly the step, although the window (and with it the offset
// relative to it) moves underneath.
void test_scrolling_is_continuous() {
    Fixture f;
    // Rows are 32 px (the fixed item extent) with a 4 px gap.
    const float step = 36.0f * 5.0f;
    for (int index = 1; index <= 20; ++index) {
        f.scroll_by(step);
        const Top top = top_row(*f.list);
        const std::string expected = "row-" + std::to_string(index * 5) + " # 0";
        check(top.text == expected, "scroll step " + std::to_string(index) + " shows " +
                                        expected + ", got " + top.text);
        check(std::fabs(top.y) < 0.5f, "the row keeps its place at the top");
    }
}

// Rows inserted or removed above the viewport (a chat's history, a trimmed head) leave the row at
// the top where it was.
void test_rows_change_above_the_viewport() {
    Fixture f;
    f.scroll_by(36.0f * 20.0f + 10.0f);
    check(top_row(*f.list).text == "row-20 # 0", "scrolled to row 20");

    const auto expect_row_20 = [&f](std::string_view what) {
        const Top top = top_row(*f.list);
        check(top.text == "row-20 # 0",
              std::string(what) + ": row 20 stays on top, got " + top.text);
        check(std::fabs(top.y + 10.0f) < 0.5f,
              std::string(what) + ": at the same offset, got " + std::to_string(top.y));
    };

    std::vector<std::string> items = make_items(-5, 0);
    const std::vector<std::string> base = make_items(0, 1000);
    items.insert(items.end(), base.begin(), base.end());
    f.demo.set_items(items);
    f.settle();
    expect_row_20("five rows prepended");

    f.demo.set_items(make_items(10, 1000));
    f.settle();
    expect_row_20("fifteen rows removed from the head");

    f.demo.set_items(make_items(10, 2000));
    f.settle();
    expect_row_20("rows appended below (the geometry grows)");

    // The top row itself goes: the next surviving row keeps its place.
    std::vector<std::string> without = make_items(10, 20);
    const std::vector<std::string> rest = make_items(21, 2000);
    without.insert(without.end(), rest.begin(), rest.end());
    f.demo.set_items(without);
    f.settle();
    const Top next = top_row(*f.list);
    // Row 21 stays 26 px below the top, so the row above it (19) shows in the gap.
    check(next.text == "row-19 # 0", "the row above fills the gap, got " + next.text);
    check(std::fabs(next.y + 10.0f) < 0.5f,
          "row 21 keeps its place, so row 19 sits at " + std::to_string(next.y));
}

// overflow-anchor: none keeps the offset, so the rows move under it.
void test_opt_out() {
    Fixture f;
    f.list->set_overflow_anchor(ui::OverflowAnchor::None);
    f.scroll_by(36.0f * 20.0f);
    std::vector<std::string> items = make_items(-5, 1000);
    f.demo.set_items(items);
    f.settle();
    check(top_row(*f.list).text == "row-15 # 0",
          "with anchoring off the offset stays, got " + top_row(*f.list).text);
}

// At the top of the range new rows come into view (CSS Scroll Anchoring).
void test_top_is_not_anchored() {
    Fixture f;
    f.demo.set_items(make_items(-5, 1000));
    f.settle();
    check(top_row(*f.list).text == "row--5 # 0",
          "the prepended row shows at the top, got " + top_row(*f.list).text);
}

} // namespace

int main() {
    test_scrolling_is_continuous();
    test_rows_change_above_the_viewport();
    test_opt_out();
    test_top_is_not_anchored();
    if (failures != 0) {
        testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    testing::out() << "codegen virtual anchor runtime tests passed\n";
    return 0;
}
