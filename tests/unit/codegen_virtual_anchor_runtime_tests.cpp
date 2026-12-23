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

    void scroll_by(float delta) {
        (void)ui::scroll_by(*list, 0.0f, delta);
        settle();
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

} // namespace

int main() {
    test_scrolling_is_continuous();
    if (failures != 0) {
        testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    testing::out() << "codegen virtual anchor runtime tests passed\n";
    return 0;
}
