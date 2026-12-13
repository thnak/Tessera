// SPDX-License-Identifier: MIT
//
// A `box-shadow` transition (issue #462) changes the shadow's reach every frame. The damage of a
// frame has to cover the reach the shadow had on the previous frame as well as the new one, or a
// shrinking blur leaves stale shadow pixels behind. The same reach treatment covers the other
// reach-carrying sampled properties (issue #1738): `text-shadow` and the `filter` halo.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"

#include <map>
#include <utility>

namespace {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_pipeline_shadow_damage: " << message << "\n";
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

void clear_tree(Node& node) {
    node.clear_dirty(Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

bool covers_shrinking_reach(const tessera::ui::frame::FrameRender& render) {
    // The box spans x 150..200. Both scenarios below start from a 40 px blur reach (so the old
    // damage spans roughly x 110..240) and shrink to 8 px; the old reach must be repainted.
    for (const auto& scissor : render.redraw_plan.scissors) {
        if (scissor.x <= 112 && scissor.x + static_cast<int>(scissor.width) >= 238) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    Node root(1);
    root.set_bounds({0, 0, 400, 400});
    Node& box = root.add_child(std::make_unique<Node>(2));
    box.set_bounds({150, 150, 50, 50});
    clear_tree(root);

    StubStyles styles;
    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{400, 400}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);

    auto step = [&](const char* property, const char* value) {
        ComputedStyle style;
        style.set(property, value);
        styles.set(2, style);
        box.mark_dirty(Dirty::Style);
        FrameTick tick = pipeline.tick(root, 0.016);
        pipeline.sync_style(root, styles, tick);
        const auto render = pipeline.finish_frame(root);
        clear_tree(root);
        return render;
    };

    bool ok = true;
    // Frame 1: a wide shadow (reach: blur 40 px, so the box grows by about 40 on every side).
    step("box-shadow", "0 0 40px 0 #000");
    // Frame 2: the blur shrinks the way a transition's later ticks do.
    const auto shrunk = step("box-shadow", "0 0 8px 0 #000");
    ok = expect(shrunk.should_render, "a shrinking shadow makes a frame due") && ok;
    // The old reach (150 - 40 = 110 on the left, 200 + 40 = 240 on the right) must be repainted.
    ok = expect(covers_shrinking_reach(shrunk), "damage covers the previous, wider shadow reach") &&
         ok;

    // Same shape for `text-shadow` (issue #1738): its reach folds into the synced outsets, and
    // the sampled value's reach is damaged the same way.
    step("text-shadow", "0 0 40px #000");
    const auto text_shrunk = step("text-shadow", "0 0 8px #000");
    ok = expect(text_shrunk.should_render, "a shrinking text-shadow makes a frame due") && ok;
    ok = expect(covers_shrinking_reach(text_shrunk),
                "damage covers the previous, wider text-shadow reach") &&
         ok;

    // And for the `filter` halo (issue #1738): a blur grows every side by 3 sigma, so 40 px of
    // blur reaches far past the box and the shrink must clear the old halo.
    step("filter", "blur(40px)");
    const auto halo_shrunk = step("filter", "blur(8px)");
    ok = expect(halo_shrunk.should_render, "a shrinking filter halo makes a frame due") && ok;
    ok = expect(covers_shrinking_reach(halo_shrunk),
                "damage covers the previous, wider filter halo") &&
         ok;
    return ok ? 0 : 1;
}
