// SPDX-License-Identifier: MIT
//
// Removing a node, or taking it out of the rendered tree with `display: none`, ends the CSS
// animations and transitions of the whole subtree. A looping spinner that stayed in the runtime
// kept the frame loop awake, although a static UI must idle with zero presents. Parked and
// `visibility: hidden` subtrees are still in CSS's tree, so their animations persist, but a
// looping one that shows nothing there does not wake the loop.
//
// Deterministic: a manual clock, no GPU, no wall clock.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>

namespace {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::Node;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::SceneStyleTree;

constexpr double kDt = 1.0 / 60.0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "animation_detach: " << message << "\n";
    }
    return condition;
}

const CompiledStyleSheet& sheet() {
    static const CompiledStyleSheet compiled =
        compile_stylesheet("@keyframes spin { from { opacity: 0; } to { opacity: 1; } }"
                           ".spin { animation: spin 1s linear infinite; }"
                           ".hold { animation: spin 10ms linear forwards; }"
                           ".fade { opacity: 1; transition: opacity 10s linear; }"
                           ".fade.dim { opacity: 0.25; }"
                           ".gone { display: none; }"
                           ".unseen { visibility: hidden; }"
                           "@keyframes widen { from { width: 10px; } to { width: 20px; } }"
                           ".widen { animation: widen 1s linear infinite; }"
                           ".long { animation: spin 1s linear 1000; }");
    return compiled;
}

// One pipeline over a real cascade: root (1) > panel (2) > icon (3).
class Fixture {
public:
    Fixture()
        : loop_(clock_),
          damage_(DamageConfig{Extent2D{400, 400}, 8}),
          pipeline_(animations_, loop_, tracker_, damage_, dirty_) {
        pipeline_.set_style_keyframes(&sheet().keyframes());
        root_.set_bounds({0.0f, 0.0f, 400.0f, 400.0f});
        auto panel = std::make_unique<Node>(2);
        panel->set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
        auto icon = std::make_unique<Node>(3);
        icon->set_bounds({0.0f, 0.0f, 40.0f, 40.0f});
        icon_ = &panel->add_child(std::move(icon));
        panel_ = &root_.add_child(std::move(panel));
        frame();
    }

    // One frame: tick, then the style stage when the tick asks for it, then finish.
    FrameTick frame(double dt = kDt) {
        clock_.advance(dt);
        (void)loop_.tick();
        const FrameTick tick = pipeline_.tick(root_, dt);
        const bool restyle = tick.needs_style || tick.needs_layout;
        if (restyle) {
            tree_ = std::make_unique<SceneStyleTree>(root_);
            provider_ = std::make_unique<SceneStyleProvider>(sheet(), *tree_);
        }
        (void)pipeline_.sync_style(root_, *provider_, tick, false);
        (void)pipeline_.finish_frame(root_);
        root_.clear_dirty(Dirty::All);
        panel_clear();
        loop_.clear_render_dirty();
        return tick;
    }

    // True when nothing keeps the loop rendering: no animation asked for another frame.
    bool settles() {
        for (int i = 0; i < 3; ++i) {
            (void)frame();
        }
        const FrameTick tick = frame();
        clock_.advance(kDt);
        return !tick.animation->keep_awake && !loop_.tick().should_render;
    }

    void classes(Node& node, const char* names) {
        node.set_class_name(names);
        node.mark_dirty(Dirty::Style);
    }

    [[nodiscard]] Node& root() {
        return root_;
    }
    [[nodiscard]] Node& panel() {
        return *panel_;
    }
    [[nodiscard]] Node& icon() {
        return *icon_;
    }
    [[nodiscard]] AnimationRuntime& animations() {
        return animations_;
    }

private:
    void panel_clear() {
        for (const auto& child : root_.children()) {
            child->clear_dirty(Dirty::All);
            for (const auto& grandchild : child->children()) {
                grandchild->clear_dirty(Dirty::All);
            }
        }
    }

    ManualClock clock_;
    RuntimeLoop loop_;
    DamageTracker tracker_;
    DamageAccumulator damage_;
    DirtyPass dirty_;
    Node root_{1};
    AnimationRuntime animations_;
    FramePipeline pipeline_;
    Node* panel_ = nullptr;
    Node* icon_ = nullptr;
    std::unique_ptr<SceneStyleTree> tree_;
    std::unique_ptr<SceneStyleProvider> provider_;
};

// Starts `names` on the icon and runs a few frames.
void start(Fixture& fx, const char* names) {
    fx.classes(fx.icon(), names);
    (void)fx.frame();
    (void)fx.frame();
}

bool test_removed_node_and_subtree() {
    Fixture node;
    start(node, "spin");
    bool ok = expect(node.animations().active() == 1, "the spinner runs");
    ok = expect(!node.settles(), "a running spinner keeps the loop awake") && ok;
    const auto removed_icon = node.panel().remove_child(node.icon());
    ok = expect(node.settles(), "a removed spinner lets the loop idle") && ok;
    ok = expect(node.animations().active() == 0, "the removed node's entry is gone") && ok;

    Fixture subtree;
    start(subtree, "spin");
    const auto removed_panel = subtree.root().remove_child(subtree.panel());
    ok = expect(subtree.settles(), "a removed ancestor lets the loop idle") && ok;
    ok = expect(subtree.animations().active() == 0, "the descendant's entry is gone") && ok;
    return ok;
}

bool test_removed_fill_and_transition() {
    Fixture fill;
    start(fill, "hold");
    bool ok = expect(fill.animations().settled() == 1, "the fill is retained");
    const auto removed_fill = fill.panel().remove_child(fill.icon());
    (void)fill.settles();
    ok = expect(fill.animations().settled() == 0, "the removed node's fill is dropped") && ok;

    Fixture fade;
    start(fade, "fade");
    fade.classes(fade.icon(), "fade dim");
    (void)fade.frame();
    ok = expect(fade.animations().active() == 1, "the transition runs") && ok;
    const auto removed_fade = fade.panel().remove_child(fade.icon());
    ok = expect(fade.settles(), "a removed transition lets the loop idle") && ok;
    ok = expect(fade.animations().active() == 0, "the transition entry is gone") && ok;
    return ok;
}

bool test_move_keeps_and_reattach_restarts() {
    Fixture move;
    start(move, "spin");
    const auto id = move.animations().entries().front().id;
    auto icon = move.panel().remove_child(move.icon());
    move.root().add_child(std::move(icon));
    (void)move.frame();
    bool ok =
        expect(move.animations().active() == 1 && move.animations().entries().front().id == id,
               "a move inside one frame keeps the running animation");

    Fixture again;
    start(again, "spin");
    const auto first = again.animations().entries().front().id;
    auto away = again.panel().remove_child(again.icon());
    (void)again.frame();
    again.panel().add_child(std::move(away));
    (void)again.frame();
    ok = expect(again.animations().active() == 1 &&
                    again.animations().entries().front().id != first &&
                    again.animations().entries().front().elapsed < 2.0 * kDt,
                "a re-attached node starts its animation from the beginning") &&
         ok;
    return ok;
}

bool test_display_none() {
    bool ok = true;
    for (const bool ancestor : {false, true}) {
        Fixture fx;
        start(fx, "spin");
        Node& hidden = ancestor ? fx.panel() : fx.icon();
        const std::string before(hidden.class_name());
        fx.classes(hidden, ancestor ? "gone" : "spin gone");
        ok = expect(fx.settles(), "display: none lets the loop idle") && ok;
        ok = expect(fx.animations().active() == 0, "display: none ends the animation") && ok;
        fx.classes(hidden, before.c_str());
        (void)fx.frame();
        ok = expect(fx.animations().active() == 1, "showing it again starts it anew") && ok;
    }
    return ok;
}

bool test_program_hidden() {
    Fixture fx;
    start(fx, "spin");
    fx.panel().set_visible(false);
    bool ok = expect(fx.settles(), "an invisible subtree lets the loop idle");
    ok = expect(fx.animations().active() == 0, "an invisible subtree has no animation") && ok;
    fx.panel().set_visible(true);
    (void)fx.frame();
    ok = expect(fx.animations().active() == 1, "visible again starts it anew") && ok;
    return ok;
}

bool test_persisting_subtrees() {
    Fixture unseen;
    start(unseen, "spin");
    const auto id = unseen.animations().entries().front().id;
    unseen.classes(unseen.icon(), "spin unseen");
    (void)unseen.frame();
    bool ok =
        expect(unseen.animations().active() == 1 && unseen.animations().entries().front().id == id,
               "visibility: hidden keeps the animation running");

    Fixture parked;
    start(parked, "spin");
    const auto kept = parked.animations().entries().front().id;
    parked.panel().park();
    (void)parked.frame();
    parked.panel().unpark();
    (void)parked.frame();
    ok = expect(parked.animations().active() == 1 &&
                    parked.animations().entries().front().id == kept,
                "a parked subtree keeps its animation") &&
         ok;
    return ok;
}

// Runs the unseen change, checks the loop idles with the entry kept, then shows it again after a
// gap: the clock went on while nothing ran, and the loop wakes again.
template<typename Hide, typename Show>
bool sleeps_and_resumes(const std::string& what, Hide hide, Show show) {
    Fixture fx;
    start(fx, "spin");
    const auto id = fx.animations().entries().front().id;
    hide(fx);
    bool ok = expect(fx.settles(), what + " lets the loop idle");
    ok = expect(fx.animations().active() == 1 && fx.animations().entries().front().id == id,
                what + " keeps the entry") &&
         ok;
    const double before = fx.animations().entries().front().elapsed;
    show(fx);
    (void)fx.frame(10.25);
    ok = expect(fx.animations().entries().front().elapsed > before + 10.0,
                what + " does not stop the timing") &&
         ok;
    ok = expect(!fx.settles(), what + " over, the animation wakes the loop again") && ok;
    return ok;
}

bool test_unseen_loop_sleeps() {
    bool ok = sleeps_and_resumes(
        "visibility: hidden", [](Fixture& fx) { fx.classes(fx.icon(), "spin unseen"); },
        [](Fixture& fx) { fx.classes(fx.icon(), "spin"); });
    ok = sleeps_and_resumes(
             "a hidden ancestor", [](Fixture& fx) { fx.classes(fx.panel(), "unseen"); },
             [](Fixture& fx) { fx.classes(fx.panel(), ""); }) &&
         ok;
    ok = sleeps_and_resumes(
             "a parked ancestor", [](Fixture& fx) { fx.panel().park(); },
             [](Fixture& fx) { fx.panel().unpark(); }) &&
         ok;
    return ok;
}

bool test_unseen_wakes_that_must_stay() {
    // A hidden box keeps its place, so an animated width still moves what is after it.
    Fixture widen;
    start(widen, "widen");
    widen.classes(widen.icon(), "widen unseen");
    bool ok = expect(!widen.settles(), "a hidden layout animation keeps running");

    // A finite one ends by itself and reports its end.
    Fixture finite;
    start(finite, "long");
    finite.classes(finite.icon(), "long unseen");
    ok = expect(!finite.settles(), "a finite hidden animation runs to its end") && ok;

    // The box of a parked node is still painted: only what is below it is not.
    Fixture own;
    start(own, "spin");
    auto child = std::make_unique<Node>(4);
    own.icon().add_child(std::move(child));
    own.icon().park();
    ok = expect(!own.settles(), "the parked node's own animation shows") && ok;
    return ok;
}

// Waking after a long sleep reports one iteration event, as a browser does per frame, not one for
// every boundary that passed.
bool test_iterations_after_sleep() {
    Fixture fx;
    int iterations = 0;
    (void)fx.animations().add_event_listener(
        [&iterations](const tessera::ui::animation::AnimationEvent& event) {
            iterations += event.phase == tessera::ui::animation::AnimationPhase::Iteration ? 1 : 0;
        });
    start(fx, "spin");
    fx.panel().park();
    bool ok = expect(fx.settles(), "parked, it idles");
    iterations = 0;
    fx.panel().unpark();
    (void)fx.frame(100.0);
    ok =
        expect(iterations == 1, "one event for the whole gap, got " + std::to_string(iterations)) &&
        ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_removed_node_and_subtree() && ok;
    ok = test_removed_fill_and_transition() && ok;
    ok = test_move_keeps_and_reattach_restarts() && ok;
    ok = test_display_none() && ok;
    ok = test_program_hidden() && ok;
    ok = test_persisting_subtrees() && ok;
    ok = test_unseen_loop_sleeps() && ok;
    ok = test_unseen_wakes_that_must_stay() && ok;
    ok = test_iterations_after_sleep() && ok;
    return ok ? 0 : 1;
}
