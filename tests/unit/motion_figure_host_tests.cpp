// SPDX-License-Identifier: MIT
//
// MotionFigureHost (ADR-134 slice 4): a TimelinePlayer + MotionPath figure hosted as in-pass
// node content. The host ticks visible players, holds hidden ones, damages only nodes whose
// sampled dot moved, and paints the route + revealed prefix inside the node's own paint slot
// so a later sibling covers it like ordinary content.

#include "paint_cache_test_support.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/animation/motion_figure_host.hpp"
#include "tessera/ui/animation/timeline_player.hpp"
#include "tessera/ui/dirty.hpp"

#include <cmath>
#include <memory>
#include <string>

namespace {

namespace path = tessera::rendering::path;
using namespace paint_cache_test;
using tessera::ui::has_flag;
using tessera::ui::animation::MotionFigureHost;
using tessera::ui::animation::MotionPath;
using tessera::ui::animation::MotionSpeed;
using tessera::ui::animation::ScalarTrack;
using tessera::ui::animation::Timeline;
using tessera::ui::animation::TimelinePlayer;
using tessera::ui::animation::TrackId;

// Records only fill_rect calls, as their rects, so paint order and geometry are checkable.
class RectSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color&) override {
        rects.push_back(rect);
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {}

    std::vector<Rect> rects;
};

struct Scene {
    Node root{1};
    Node* figure_node = nullptr;
    Node* cover = nullptr;
    CountingStyles styles;
    TimelinePlayer player;
    MotionFigureHost host;
    TrackId track = 0;

    Scene()
        : player(Timeline{1.0}) {
        root.set_bounds({0, 0, 200, 100});
        figure_node = &root.add_child(std::make_unique<Node>(2));
        figure_node->set_bounds({10, 10, 120, 60});
        cover = &root.add_child(std::make_unique<Node>(3));
        cover->set_bounds({80, 10, 60, 60});
        styles.set(1, styled({{"background-color", "#101010"}}));
        styles.set(2, styled({{"background-color", "#202020"}}));
        styles.set(3, styled({{"background-color", "#ff0000"}}));

        track = player.timeline().add_track(ScalarTrack{{0.0, 1.0}, 0.0, 1.0, {}});
        MotionFigureHost::Figure figure;
        figure.path = MotionPath(std::vector<path::PathSegment>{
            {path::SegmentKind::move_to, {0.0F, 30.0F}, {}, {}},
            {path::SegmentKind::line_to, {100.0F, 30.0F}, {}, {}},
        });
        figure.track = track;
        figure.speed = MotionSpeed::linear();
        figure.stroke_width = 2.0F;
        figure.dot_radius = 3.0F;
        (void)host.attach(*figure_node, std::move(figure), player);
    }

    void settle() {
        clear_all(root);
    }
};

PaintContext hooked(const Scene& scene) {
    PaintContext context;
    context.node_hook = &scene.host;
    return context;
}

std::vector<Rect> paint(Scene& scene) {
    RectSink sink;
    (void)paint_scene(scene.root, scene.styles, sink, hooked(scene));
    return sink.rects;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01F;
}

bool attach_detach_and_tick_damage() {
    Scene scene;
    bool ok = expect(scene.host.size() == 1, "one figure attached");
    TimelinePlayer other;
    MotionFigureHost::Figure extra;
    ok =
        expect(!scene.host.attach(*scene.figure_node, extra, other), "a node attaches only once") &&
        ok;
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "attach damages the node") &&
         ok;

    scene.settle();
    scene.player.play();
    auto tick = scene.host.tick(0.25);
    ok = expect(tick.advanced == 1 && tick.damaged == 1 && tick.finished == 0,
                "a playing tick advances and damages") &&
         ok;
    ok = expect(has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint) &&
                    has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Render),
                "the damage is Paint|Render") &&
         ok;

    tick = scene.host.tick(0.75);
    ok = expect(tick.finished == 1 && tick.damaged == 1, "the finishing tick damages once") && ok;
    scene.settle();
    tick = scene.host.tick(0.25);
    ok = expect(tick.advanced == 0 && tick.damaged == 0 && !scene.host.animating(),
                "a settled figure damages nothing and wakes nothing") &&
         ok;

    scene.host.detach(*scene.figure_node);
    ok = expect(scene.host.size() == 0 &&
                    has_flag(scene.figure_node->dirty(), tessera::ui::Dirty::Paint),
                "detach damages so the area repaints") &&
         ok;
    scene.host.detach(*scene.figure_node);
    ok = expect(scene.host.size() == 0, "a second detach is a no-op") && ok;
    return ok;
}

bool hidden_node_holds_time() {
    Scene scene;
    scene.player.play();
    scene.figure_node->set_visible(false);
    scene.settle();
    const auto tick = scene.host.tick(0.5);
    bool ok = expect(tick.advanced == 0 && tick.damaged == 0, "a hidden figure does not tick");
    ok = expect(scene.player.timeline().time() == 0.0, "hidden time is held") && ok;

    scene.figure_node->set_visible(true);
    const auto resumed = scene.host.tick(0.5);
    ok = expect(resumed.advanced == 1 && near(scene.player.timeline().time(), 0.5F),
                "showing resumes from the held time") &&
         ok;
    return ok;
}

bool style_hidden_node_holds_time() {
    Scene scene;
    scene.player.play();
    scene.figure_node->set_style_hidden(true);
    scene.settle();
    bool ok = expect(!scene.host.animating(), "a CSS-hidden figure reports no animation");
    const auto tick = scene.host.tick(0.5);
    ok = expect(tick.advanced == 0 && tick.damaged == 0, "a CSS-hidden figure does not tick") && ok;
    ok = expect(scene.player.timeline().time() == 0.0, "CSS-hidden time is held") && ok;

    scene.figure_node->set_style_hidden(false);
    const auto resumed = scene.host.tick(0.5);
    ok = expect(resumed.advanced == 1 && near(scene.player.timeline().time(), 0.5F),
                "unhiding resumes from the held time") &&
         ok;
    ok = expect(scene.host.animating(), "unhiding reports animation again") && ok;
    return ok;
}

bool paints_in_the_nodes_slot() {
    Scene scene;
    scene.player.play();
    (void)scene.host.tick(0.5);
    const auto rects = paint(scene);
    bool ok = expect(rects.size() > 3, "the figure emits route rects");
    // root background, figure background, route rects..., covering sibling background last:
    // the sibling paints after (above) the figure content.
    ok = expect(!rects.empty() && near(rects.back().x, 80.0F) && near(rects.back().y, 10.0F),
                "a later sibling paints above the figure") &&
         ok;
    // The dot sits at the route midpoint (path progress 0.5 at t=0.5), inset by the node box:
    // center (10+50, 10+30), emitted as a 6x6 rect.
    bool dot_found = false;
    for (const Rect& rect : rects) {
        if (near(rect.width, 6.0F) && near(rect.height, 6.0F) && near(rect.x, 57.0F) &&
            near(rect.y, 37.0F)) {
            dot_found = true;
        }
    }
    ok = expect(dot_found, "the dot paints at the sampled path position") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = attach_detach_and_tick_damage();
    ok = hidden_node_holds_time() && ok;
    ok = style_hidden_node_holds_time() && ok;
    ok = paints_in_the_nodes_slot() && ok;
    return ok ? 0 : 1;
}
