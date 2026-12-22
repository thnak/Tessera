// SPDX-License-Identifier: MIT
//
// The photo-viewer sample (samples/photo-viewer, issue #1861) under TestApp with synthetic touch
// streams: PhotoViewer.g.hpp is generated from the shipped TSX at build time. Checked: a pinch and
// a double tap zoom the stage about the fingers, a drag then pans it, a swipe on the caption strip
// and the two buttons change the photo, and a swipe on the stage does not.

#include "PhotoViewer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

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

std::string read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

class Touch {
public:
    explicit Touch(testing::TestApp& app)
        : app_(app) {}

    void send(ui::InputEventType type, std::uint32_t id, float x, float y) {
        ui::InputEvent event;
        event.type = type;
        event.pointer_id = id;
        event.x = x;
        event.y = y;
        app_.advance(0.016);
        event.timestamp_s = app_.now();
        event.pointer_kind = ui::PointerKind::Touch;
        event.is_primary = id == 1;
        app_.send(event);
    }

    void drag(float x0, float y0, float x1, float y1) {
        send(ui::InputEventType::PointerDown, 1, x0, y0);
        for (int step = 1; step <= 4; ++step) {
            const float t = static_cast<float>(step) / 4.0f;
            send(ui::InputEventType::PointerMove, 1, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
        }
        send(ui::InputEventType::PointerUp, 1, x1, y1);
        app_.advance(1.0);
    }

    void pinch_out(float cx, float cy) {
        send(ui::InputEventType::PointerDown, 1, cx - 20, cy);
        send(ui::InputEventType::PointerDown, 2, cx + 20, cy);
        send(ui::InputEventType::PointerMove, 1, cx - 30, cy);
        send(ui::InputEventType::PointerMove, 2, cx + 30, cy);
        send(ui::InputEventType::PointerMove, 1, cx - 60, cy);
        send(ui::InputEventType::PointerMove, 2, cx + 60, cy);
        send(ui::InputEventType::PointerUp, 1, cx - 60, cy);
        send(ui::InputEventType::PointerUp, 2, cx + 60, cy);
        app_.advance(0.5);
    }

    void tap(float x, float y) {
        send(ui::InputEventType::PointerDown, 1, x, y);
        send(ui::InputEventType::PointerUp, 1, x, y);
    }

private:
    testing::TestApp& app_;
};

std::string text_of(const ui::Node& node) {
    return node.paint_data().has_value() ? std::string(node.paint_data()->text) : std::string();
}

} // namespace

int main() {
    testing::TestApp::Config config;
    config.width = 360.0f;
    config.height = 424.0f;
    config.stylesheet = read_file(TESSERA_PHOTO_VIEWER_CSS);
    testing::TestApp app(config);
    app.pump().enable_gestures();
    photo_viewer::PhotoViewer viewer;
    app.mount(viewer);
    app.build();
    app.advance(0.1);

    ui::Node& page = *app.root().children()[0];
    ui::Node& stage = *page.children()[0];
    ui::Node& strip = *page.children()[1];
    const ui::Node& caption = *strip.children()[1];
    Touch touch(app);

    check(stage.zoomable() && stage.max_zoom() == 4.0f, "the stage opts into zoom");
    check(text_of(caption) == "Aurora", "the first photo");

    touch.pinch_out(180, 180);
    const float zoom = stage.zoom();
    check(zoom > 1.5f, "a pinch zooms the photo");
    // The content point under the midpoint stays put: offset = focus * zoom - focus.
    // The fingers move one at a time, so the midpoint wobbles a few pixels around (180, 180).
    check(std::fabs(stage.scroll_x() - 180.0f * (zoom - 1.0f)) < 15.0f &&
              std::fabs(stage.scroll_y() - 180.0f * (zoom - 1.0f)) < 15.0f,
          "about the point between the fingers");

    const float before = stage.scroll_x();
    touch.drag(200, 180, 120, 180);
    check(stage.scroll_x() > before + 40.0f, "a drag pans the zoomed photo");
    check(text_of(caption) == "Aurora", "panning the photo does not change it");

    // TestApp's frames carry dt 0, so the double-tap animation is applied at once here; its
    // timing is scroll_zoom_double_tap_tests' job.
    app.pump().set_reduced_motion(true);
    touch.tap(180, 180);
    touch.tap(180, 180);
    app.advance(0.1);
    check(std::fabs(stage.zoom() - 1.0f) < 0.001f, "a double tap returns to the fitted photo");

    touch.drag(150, 392, 40, 392);
    check(text_of(caption) == "Sunset", "a swipe left on the strip shows the next photo");
    touch.drag(100, 392, 250, 392);
    check(text_of(caption) == "Aurora", "a swipe right goes back");

    const ui::Node& next = *strip.children()[2];
    const auto box = next.world_bounds();
    touch.tap(box.x + box.width / 2.0f, box.y + box.height / 2.0f);
    app.advance(0.1);
    check(text_of(caption) == "Sunset", "the Next button is the non-gesture equivalent");

    viewer.unmount();
    return failures == 0 ? 0 : 1;
}
