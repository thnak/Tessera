// SPDX-License-Identifier: MIT
//
// `visibility` transitions through the frame pipeline (issue #1313): a node stays rendered until
// its exit transition ends, fades in when shown again, and a delayed transition shows its start
// value during the delay. The style stage runs only when the tick asks for it, as in the host, so
// these also check that a finishing exit transition requests the restyle that hides the node.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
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
using tessera::ui::animation::apply_animation_result;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::SceneStyleProvider;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::SceneStyleTree;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "visibility_transition: " << message << "\n";
        ++failures;
    }
}

// A `menu` (id 2) with one child (id 3) under the root, driven the way the host drives a pipeline.
class Fixture {
public:
    explicit Fixture(const CompiledStyleSheet& sheet)
        : loop_(clock_),
          damage_(DamageConfig{Extent2D{400, 400}, 8}),
          pipeline_(animations_, loop_, tracker_, damage_, dirty_),
          sheet_(&sheet) {
        root_.set_bounds({0.0f, 0.0f, 400.0f, 400.0f});
    }

    void add_menu(const char* classes) {
        menu_ = &root_.add_child(std::make_unique<Node>(2));
        menu_->set_class_name(classes);
        menu_->set_bounds({0.0f, 0.0f, 40.0f, 40.0f});
        item_ = &menu_->add_child(std::make_unique<Node>(3));
        item_->set_class_name("item");
        item_->set_bounds({0.0f, 0.0f, 40.0f, 20.0f});
        refresh();
        (void)frame(0.0, true);
    }

    void set_classes(const char* classes) {
        menu_->set_class_name(classes);
        menu_->mark_dirty(Dirty::Style);
        refresh();
    }

    // Returns the opacity the frame shows for the menu, or -1 when nothing animates it.
    float frame(double dt, bool force = false) {
        const FrameTick tick = pipeline_.tick(root_, dt);
        ComputedStyle animated = provider_->compute(*menu_);
        apply_animation_result(animated, *tick.animation, 2);
        bool sampled = false;
        for (const auto& sample : tick.animation->samples) {
            sampled = sampled || sample.target == 2;
        }
        const auto opacity = animated.find("opacity");
        const float shown =
            sampled && opacity != nullptr ? std::stof(std::string(*opacity)) : -1.0f;
        pipeline_.sync_style(root_, *provider_, tick, force);
        pipeline_.sample_started_animations(root_);
        (void)pipeline_.finish_frame(root_);
        root_.clear_dirty(Dirty::All);
        menu_->clear_dirty(Dirty::All);
        item_->clear_dirty(Dirty::All);
        return shown;
    }

    [[nodiscard]] Node& menu() {
        return *menu_;
    }
    [[nodiscard]] Node& item() {
        return *item_;
    }
    [[nodiscard]] AnimationRuntime& animations() {
        return animations_;
    }

private:
    void refresh() {
        tree_ = std::make_unique<SceneStyleTree>(root_);
        provider_ = std::make_unique<SceneStyleProvider>(*sheet_, *tree_);
    }

    ManualClock clock_;
    RuntimeLoop loop_;
    DamageTracker tracker_;
    DamageAccumulator damage_;
    DirtyPass dirty_;
    Node root_{1};
    AnimationRuntime animations_;
    FramePipeline pipeline_;
    const CompiledStyleSheet* sheet_ = nullptr;
    std::unique_ptr<SceneStyleTree> tree_;
    std::unique_ptr<SceneStyleProvider> provider_;
    Node* menu_ = nullptr;
    Node* item_ = nullptr;
};

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

const char* const kMenu = ".menu { visibility: hidden; opacity: 0; "
                          "transition: opacity 200ms linear, visibility 200ms linear; }"
                          ".menu.open { visibility: visible; opacity: 1; }";

// Fades out before hiding, then fades back in.
void exit_and_entry() {
    const CompiledStyleSheet sheet = compile_stylesheet(kMenu);
    Fixture fixture(sheet);
    fixture.add_menu("menu open");
    expect(!fixture.menu().style_hidden(), "starts shown");

    fixture.set_classes("menu");
    (void)fixture.frame(0.0);
    expect(!fixture.menu().style_hidden(), "stays rendered on the frame that starts the exit");
    expect(!fixture.item().style_hidden(), "its child stays rendered too");
    const float mid = fixture.frame(0.1);
    expect(near(mid, 0.5f), "halfway through the fade-out");
    expect(!fixture.menu().style_hidden(), "stays rendered mid-exit");
    (void)fixture.frame(0.15);
    expect(fixture.menu().style_hidden(), "hides when the transition finishes");
    expect(fixture.animations().active() == 0, "the runtime settles");

    fixture.set_classes("menu open");
    (void)fixture.frame(0.0);
    expect(!fixture.menu().style_hidden(), "shown at once on the way in");
    expect(near(fixture.frame(0.1), 0.5f), "fades in from the hidden state");
}

// Closing and reopening mid-exit retargets from what is on screen.
void reversed_exit() {
    const CompiledStyleSheet sheet = compile_stylesheet(kMenu);
    Fixture fixture(sheet);
    fixture.add_menu("menu open");
    fixture.set_classes("menu");
    (void)fixture.frame(0.0);
    (void)fixture.frame(0.1);
    fixture.set_classes("menu open");
    (void)fixture.frame(0.0);
    expect(near(fixture.frame(0.1), 0.75f), "opacity continues from the displayed value");
    (void)fixture.frame(0.3);
    expect(!fixture.menu().style_hidden(), "the abandoned exit does not hide the node");
    expect(fixture.animations().active() == 0, "nothing is left running");
}

// `visibility 0s <delay>`: the common "hide after the fade" spelling, with `transition: all`.
void delayed_hide() {
    const CompiledStyleSheet sheet =
        compile_stylesheet(".menu { visibility: hidden; transition: visibility 0s 200ms; }"
                           ".menu.open { visibility: visible; }");
    Fixture fixture(sheet);
    fixture.add_menu("menu open");
    fixture.set_classes("menu");
    (void)fixture.frame(0.0);
    (void)fixture.frame(0.15);
    expect(!fixture.menu().style_hidden(), "still shown during the delay");
    (void)fixture.frame(0.1);
    expect(fixture.menu().style_hidden(), "hidden after the delay");
}

// A delayed transition shows its before-change value for the whole delay.
void delay_holds_the_start_value() {
    const CompiledStyleSheet sheet =
        compile_stylesheet(".menu { opacity: 1; transition: opacity 100ms linear 200ms; }"
                           ".menu.dim { opacity: 0; }");
    Fixture fixture(sheet);
    fixture.add_menu("menu");
    fixture.set_classes("menu dim");
    (void)fixture.frame(0.0);
    expect(near(fixture.frame(0.1), 1.0f), "the start value during the delay");
    expect(near(fixture.frame(0.15), 0.5f), "then the transition");

    // A step function has not jumped yet during the delay.
    const CompiledStyleSheet stepped =
        compile_stylesheet(".menu { opacity: 1; transition: opacity 100ms step-start 200ms; }"
                           ".menu.dim { opacity: 0; }");
    Fixture steps(stepped);
    steps.add_menu("menu");
    steps.set_classes("menu dim");
    (void)steps.frame(0.0);
    expect(near(steps.frame(0.1), 1.0f), "step-start waits for the delay to end");
    expect(near(steps.frame(0.15), 0.0f), "then jumps");
}

// Without a `visibility` transition the node hides at once, and reduced motion keeps the
// accompanying opacity fade visible.
void no_hold_and_reduced_motion() {
    const CompiledStyleSheet instant =
        compile_stylesheet(".menu { visibility: hidden; transition: opacity 200ms; }"
                           ".menu.open { visibility: visible; }");
    Fixture fixture(instant);
    fixture.add_menu("menu open");
    fixture.set_classes("menu");
    (void)fixture.frame(0.0);
    expect(fixture.menu().style_hidden(), "hides at once without a visibility transition");

    const CompiledStyleSheet sheet = compile_stylesheet(kMenu);
    Fixture reduced(sheet);
    reduced.animations().set_reduced_motion(true);
    reduced.add_menu("menu open");
    reduced.set_classes("menu");
    (void)reduced.frame(0.0);
    expect(!reduced.menu().style_hidden(), "reduced motion still holds for its short fade");
    (void)reduced.frame(0.5);
    expect(reduced.menu().style_hidden(), "and then hides");
}

// `display` with `transition-behavior: allow-discrete` (issue #1313): the node stays rendered
// until the run ends; without `allow-discrete` it goes at once.
void display_exit() {
    const char* const sheet_text =
        ".menu { display: none; opacity: 0; "
        "transition: opacity 200ms linear, display 200ms allow-discrete; }"
        ".menu.open { display: flex; opacity: 1; }";
    const CompiledStyleSheet sheet = compile_stylesheet(sheet_text);
    Fixture fixture(sheet);
    fixture.add_menu("menu open");
    fixture.set_classes("menu");
    (void)fixture.frame(0.0);
    expect(!fixture.menu().style_hidden(), "display: stays rendered on the exit's first frame");
    expect(!fixture.item().style_hidden(), "display: its child stays with it");
    expect(near(fixture.frame(0.1), 0.5f), "display: the fade runs");
    expect(!fixture.menu().style_hidden(), "display: rendered mid-exit");
    (void)fixture.frame(0.15);
    expect(fixture.menu().style_hidden(), "display: hidden when the transition finishes");
    expect(fixture.animations().active() == 0, "display: the runtime settles");

    const CompiledStyleSheet normal = compile_stylesheet(
        ".menu { display: none; transition: display 200ms; } .menu.open { display: flex; }");
    Fixture instant(normal);
    instant.add_menu("menu open");
    instant.set_classes("menu");
    (void)instant.frame(0.0);
    expect(instant.menu().style_hidden(), "display: no hold without allow-discrete");
}

} // namespace

int main() {
    display_exit();
    exit_and_entry();
    reversed_exit();
    delayed_hide();
    delay_holds_the_start_value();
    no_hold_and_reduced_motion();
    return failures == 0 ? 0 : 1;
}
