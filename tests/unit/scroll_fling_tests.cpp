// SPDX-License-Identifier: MIT
//
// Touch drag, release and fling through InputPump (issue #1403,
// docs/specs/interaction-defaults-v1.md sections 7.1 and 7.3): a drag past an edge stretches it,
// the release springs it back, a quick flick flies with the last 100 ms of velocity and slows by
// 0.998^ms, a stale release does not fling, and a new press catches the fling. The paint of the
// stretch is checked at the end. Deterministic: scripted timestamps and a fixed dt.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/scene_style.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace tessera::ui;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;

constexpr double kStep = 1.0 / 60.0;

bool near_zero(float value) {
    return std::abs(value) < 0.01f;
}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_fling: " << message << "\n";
    }
    return condition;
}

InputEvent touch(InputEventType type, float y, double t) {
    InputEvent event;
    event.type = type;
    event.x = 25.0f;
    event.y = y;
    event.timestamp_s = t;
    event.pointer_id = 7;
    event.pointer_kind = PointerKind::Touch;
    event.is_primary = true;
    return event;
}

// A 100 x 100 container at (10, 10) with 300 px of content (max offset 200, overscroll limit 12).
struct Scene {
    Scene() {
        root.set_bounds({0, 0, 200, 200});
        auto owner = std::make_unique<Node>(2);
        container = owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_y(true);
        container->set_content_size(100.0f, 300.0f);
        root.add_child(std::move(owner));
    }
    Node root{1};
    Node* container = nullptr;
};

struct Harness {
    Harness() {
        pump.enable_gestures();
    }
    void feed(Node& root, const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(root, loop);
    }
    ManualClock clock;
    RuntimeLoop loop{clock};
    InputPump pump;
};

// A drag up the screen (content scrolls toward its end) at 'speed' px/s sampled every 10 ms, then a
// release 'gap' seconds after the last sample. Returns the time of the release.
double drag_up(Scene& scene, Harness& harness, float from_y, float speed, int moves, double gap) {
    double t = 0.0;
    harness.feed(scene.root, touch(InputEventType::PointerDown, from_y, t));
    float y = from_y;
    for (int i = 0; i < moves; ++i) {
        t += 0.01;
        y -= speed * 0.01f;
        harness.feed(scene.root, touch(InputEventType::PointerMove, y, t));
    }
    t += gap;
    harness.feed(scene.root, touch(InputEventType::PointerUp, y, t));
    return t;
}

bool drag_past_the_edge_stretches_and_springs_back() {
    Scene scene;
    Harness harness;
    (void)scroll_to(*scene.container, 0.0f, 200.0f); // already at the end
    // Slow, so the swipe recognizer stays out: 200 px/s for 0.2 s pulls 40 px past the end.
    Node* c = scene.container;
    harness.feed(scene.root, touch(InputEventType::PointerDown, 90.0f, 0.0));
    float y = 90.0f;
    double t = 0.0;
    for (int i = 0; i < 20; ++i) {
        t += 0.01;
        y -= 2.0f;
        harness.feed(scene.root, touch(InputEventType::PointerMove, y, t));
    }
    const float stretch = c->scroll_motion().stretch[1];
    if (!expect(near_zero(c->scroll_y() - 200.0f) && stretch > 3.0f && stretch < 12.0f,
                "a drag past the end stretches the edge within the limit")) {
        return false;
    }
    // Held: it does not spring back while the pointer is down.
    for (int i = 0; i < 20; ++i) {
        (void)advance_scroll_motion(*c, kStep);
    }
    if (!expect(c->scroll_motion().stretch[1] == stretch, "held edge stays")) {
        return false;
    }
    harness.feed(scene.root, touch(InputEventType::PointerUp, y, t + 0.5));
    int frames = 0;
    while (advance_scroll_motion(*c, kStep) && frames < 300) {
        ++frames;
    }
    return expect(c->scroll_motion().at_rest() && c->scroll_y() == 200.0f && frames > 5,
                  "the release springs the stretch back to rest");
}

bool quick_flick_flies() {
    Scene scene;
    Harness harness;
    // 1200 px/s for 0.06 s is a swipe; the release comes 20 ms after the last move.
    const double release = drag_up(scene, harness, 95.0f, 1200.0f, 6, 0.02);
    (void)release;
    Node* c = scene.container;
    if (!expect(flinging(*c), "a quick flick starts a fling") ||
        !expect(c->scroll_motion().fling[1] > 900.0f && c->scroll_motion().fling[1] <= 1300.0f,
                "with about the release speed")) {
        return false;
    }
    const float before = c->scroll_y();
    for (int i = 0; i < 20; ++i) {
        (void)advance_scroll_motion(*c, kStep);
    }
    return expect(c->scroll_y() > before + 100.0f, "it keeps scrolling after the release");
}

bool stale_release_does_not_fling() {
    Scene scene;
    Harness harness;
    (void)drag_up(scene, harness, 95.0f, 1200.0f, 6, 0.12); // held still for 120 ms before lifting
    return expect(!flinging(*scene.container), "a newest sample older than 80 ms: no fling");
}

bool a_press_catches_the_fling() {
    Scene scene;
    Harness harness;
    (void)drag_up(scene, harness, 95.0f, 1200.0f, 6, 0.02);
    Node* c = scene.container;
    for (int i = 0; i < 5; ++i) {
        (void)advance_scroll_motion(*c, kStep);
    }
    const float at = c->scroll_y();
    harness.feed(scene.root, touch(InputEventType::PointerDown, 50.0f, 2.0));
    return expect(!flinging(*c) && c->scroll_y() == at,
                  "a new press stops the fling without a jump");
}

bool stretch_is_painted() {
    const auto sheet = tessera::ui::style::compile_stylesheet("");
    Scene scene;
    scene.root.set_element_kind("div");
    scene.container->set_element_kind("div");
    auto leaf = std::make_unique<Node>(3);
    leaf->set_element_kind("div");
    leaf->set_inline_style_text("background-color", "#ff0000");
    leaf->set_bounds({0, 200, 100, 100}); // the last 100 px of the content
    Node& leaf_ref = scene.container->add_child(std::move(leaf));
    (void)leaf_ref;
    tessera::ui::style::SceneStyleTree tree(scene.root);
    tessera::ui::paint::SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(scene.root, styles);
    (void)scroll_to(*scene.container, 0.0f, 200.0f);

    struct Sink final : tessera::ui::paint::PaintSink {
        void fill_rect(const tessera::rendering::rhi::Rect& r,
                       const tessera::rendering::rhi::Color& c) override {
            if (c.r == 1.0f && c.g == 0.0f) {
                leaf = r;
                ++count;
            }
        }
        void fill_rounded_rect(const tessera::rendering::rhi::Rect& r,
                               const tessera::rendering::rhi::Color& c, float) override {
            fill_rect(r, c);
        }
        tessera::rendering::rhi::Rect leaf{};
        int count = 0;
    };
    Sink rest;
    (void)tessera::ui::paint::paint_scene(scene.root, styles, rest);
    // Pull 24 raw px past the end: 12 / 100 of stretch, anchored at the bottom edge.
    (void)scroll_continuous(*scene.container, 0.0f, 24.0f, true);
    tessera::ui::paint::sync_scene_style(scene.root, styles);
    Sink pulled;
    (void)tessera::ui::paint::paint_scene(scene.root, styles, pulled);
    if (!expect(rest.count == 1 && pulled.count == 1, "the leaf paints in both states")) {
        return false;
    }
    // The leaf is 100 px tall and ends on the container's bottom edge (y = 110) at rest. Stretched
    // by 1.12 about that edge it is taller and still ends on it.
    return expect(std::abs(rest.leaf.height - 100.0f) < 0.01f &&
                      std::abs(rest.leaf.y + rest.leaf.height - 110.0f) < 0.01f,
                  "at rest the leaf fills the last 100 px") &&
           expect(pulled.leaf.height > 105.0f && pulled.leaf.height < 115.0f &&
                      std::abs(pulled.leaf.y + pulled.leaf.height - 110.0f) < 0.01f,
                  "stretched, it grows toward the pointer and the edge stays put");
}

// A sink that applies matrices, like the GPU one: the leaf is then laid out unstretched and the
// pushed matrix carries the scale, so glyphs scale with the box.
struct MatrixSink final : tessera::ui::paint::PaintSink {
    void fill_rect(const tessera::rendering::rhi::Rect& r,
                   const tessera::rendering::rhi::Color& c) override {
        if (c.r == 1.0f && c.g == 0.0f) {
            leaf = r;
        }
    }
    void fill_rounded_rect(const tessera::rendering::rhi::Rect& r,
                           const tessera::rendering::rhi::Color& c, float) override {
        fill_rect(r, c);
    }
    void fill_linear_gradient(const tessera::ui::paint::GradientDraw& draw) override {
        glow = draw;
        ++glows;
    }
    [[nodiscard]] bool supports_transform() const override {
        return true;
    }
    void push_transform(const tessera::rendering::rhi::Mat3& m) override {
        matrix = m;
        ++pushes;
    }
    void pop_transform() override {
        ++pops;
    }
    tessera::rendering::rhi::Rect leaf{};
    tessera::rendering::rhi::Mat3 matrix;
    tessera::ui::paint::GradientDraw glow;
    int pushes = 0;
    int pops = 0;
    int glows = 0;
};

MatrixSink paint_pulled(OverscrollEffect effect) {
    const auto sheet = tessera::ui::style::compile_stylesheet("");
    Scene scene;
    scene.root.set_element_kind("div");
    scene.container->set_element_kind("div");
    scene.container->set_inline_style_text("overscroll-effect",
                                           effect == OverscrollEffect::Glow ? "glow" : "stretch");
    auto leaf = std::make_unique<Node>(3);
    leaf->set_element_kind("div");
    leaf->set_inline_style_text("background-color", "#ff0000");
    leaf->set_bounds({0, 200, 100, 100});
    scene.container->add_child(std::move(leaf));
    tessera::ui::style::SceneStyleTree tree(scene.root);
    tessera::ui::paint::SceneStyleProvider styles(sheet, tree);
    tessera::ui::paint::sync_scene_style(scene.root, styles);
    (void)scroll_to(*scene.container, 0.0f, 200.0f);
    (void)scroll_continuous(*scene.container, 0.0f, 24.0f, true);
    tessera::ui::paint::sync_scene_style(scene.root, styles);
    MatrixSink sink;
    (void)tessera::ui::paint::paint_scene(scene.root, styles, sink);
    return sink;
}

bool stretch_scales_through_the_sink() {
    const MatrixSink sink = paint_pulled(OverscrollEffect::Stretch);
    // The content matrix carries the 1.08 scale about the bottom edge (y = 110), and the leaf is
    // still the 100 px box the layout gave it, so text inside would scale with it.
    return expect(sink.pushes == 1 && sink.pops == 1, "one matrix around the children") &&
           expect(std::abs(sink.matrix.m[4] - 1.08f) < 0.001f && sink.matrix.m[0] == 1.0f,
                  "the matrix scales the pulled axis only") &&
           expect(std::abs(sink.leaf.height - 100.0f) < 0.01f, "the leaf keeps its layout size");
}

bool glow_paints_an_edge_band() {
    const MatrixSink sink = paint_pulled(OverscrollEffect::Glow);
    // A glow moves nothing: no matrix, and one band hugging the bottom of the port.
    return expect(sink.pushes == 0 && sink.glows == 1, "a band and no matrix") &&
           expect(std::abs(sink.glow.rect.y + sink.glow.rect.height - 110.0f) < 0.01f &&
                      sink.glow.rect.height > 10.0f && sink.glow.rect.height <= 24.0f,
                  "the band sits on the pulled edge and is at most 24 px deep") &&
           expect(sink.glow.stops[1].color.a > 0.0f && sink.glow.stops[0].color.a == 0.0f,
                  "the colour is on the edge and fades inward");
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(drag_past_the_edge_stretches_and_springs_back());
    check(quick_flick_flies());
    check(stale_release_does_not_fling());
    check(a_press_catches_the_fling());
    check(stretch_is_painted());
    check(stretch_scales_through_the_sink());
    check(glow_paints_an_edge_band());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scroll_fling: ok\n";
    return 0;
}
