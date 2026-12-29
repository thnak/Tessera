// SPDX-License-Identifier: MIT
//
// The app's root view's background gradient covers the whole window, as a `body` background covers
// the browser canvas: sized to the view's box and repeated, measured in Chromium.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::rendering::rhi::Rect;
using tessera::ui::Node;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const Rect&, const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const Rect&, const tessera::rendering::rhi::Color&, float) override {}
    void fill_linear_gradient(const tessera::ui::paint::GradientDraw& draw) override {
        gradients.push_back(draw.rect);
    }

    std::vector<Rect> gradients;
};

// Paints one 400x300 window whose app root view is a 120px tall box, and returns the gradients.
std::vector<Rect> gradients_of(const std::string& css) {
    Node root(1);
    root.set_element_kind("Window");
    Node& view = root.add_child(std::make_unique<Node>(2));
    view.set_element_kind("View");

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 400.0F;
    config.height = 300.0F;
    tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet(css), loop, config);
    (void)host.begin_frame(1.0 / 60.0);
    RecordingSink sink;
    (void)host.paint_scene(sink); // the pass the window drivers run
    host.end_frame();
    return sink.gradients;
}

bool has_tile(const std::vector<Rect>& tiles, float y) {
    for (const Rect& tile : tiles) {
        if (tile.y == y && tile.width == 400.0F && tile.height == 120.0F) {
            return true;
        }
    }
    return false;
}

constexpr const char* kView = "View { height: 120px; width: 100%; "
                              "background-image: linear-gradient(180deg, #ff0000, #0000ff); }";

} // namespace

int main() {
    const std::vector<Rect> tiles = gradients_of(kView);
    check(tiles.size() == 3 && has_tile(tiles, 0.0F) && has_tile(tiles, 120.0F) &&
              has_tile(tiles, 240.0F),
          "the gradient repeats down the window (" + std::to_string(tiles.size()) + " draws)");
    check(gradients_of(std::string(kView) + "Window { background-color: white; }").size() == 1,
          "a window root with its own background keeps the gradient on the view");
    check(gradients_of("View { height: 120px; background-color: #ff0000; }").empty(),
          "a colour is not a gradient");
    return failures == 0 ? 0 : 1;
}
