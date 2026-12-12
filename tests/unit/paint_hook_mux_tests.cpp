// SPDX-License-Identifier: MIT
//
// PaintHookMux (ADR-135): several NodePaintHooks paint one node's slot in a deterministic order.
// The mux is exercised directly and through FramePipeline, so the documented order contract
// (registered hooks in add order, then the direct hook) is pinned where callers observe it.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/paint/paint_hook_mux.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Extent2D;
using tessera::rendering::rhi::Rect;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::DirtyPass;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::frame::FramePaint;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FramePipelineConfig;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::NodePaintHook;
using tessera::ui::paint::PaintHookMux;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_hook_mux: " << message << "\n";
    }
    return condition;
}

// Records the order in which hooks paint; the tag identifies the hook, `calls` its own count.
class RecordingHook final : public NodePaintHook {
public:
    RecordingHook(std::vector<int>& order, int tag)
        : order_(&order),
          tag_(tag) {}

    void paint_node_content(const Node&, const Rect&, float, PaintSink&) const override {
        order_->push_back(tag_);
        ++calls;
    }

    mutable std::size_t calls = 0;

private:
    std::vector<int>* order_;
    int tag_;
};

// Minimal sink: the mux only forwards, it never emits, but PaintSink requires the two pure calls.
class NullSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
};

class FixedStyles final : public StyleProvider {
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

bool same_order(const std::vector<int>& actual, std::initializer_list<int> expected) {
    return actual.size() == expected.size() &&
           std::equal(actual.begin(), actual.end(), expected.begin());
}

bool test_mux_forwards_in_add_order() {
    std::vector<int> order;
    RecordingHook first(order, 1);
    RecordingHook second(order, 2);
    PaintHookMux mux;
    Node node(1);
    node.set_bounds({0, 0, 10, 10});
    NullSink sink;

    if (!expect(mux.empty() && mux.size() == 0, "a fresh mux is empty")) {
        return false;
    }
    if (!expect(mux.add(first), "first add registers") ||
        !expect(mux.add(second), "second add registers") ||
        !expect(mux.size() == 2, "two hooks registered")) {
        return false;
    }
    // Duplicate registration is ignored: same pointer, same size, same order.
    if (!expect(!mux.add(first), "duplicate add is rejected") ||
        !expect(mux.size() == 2, "duplicate add does not grow the mux")) {
        return false;
    }

    mux.paint_node_content(node, Rect{0, 0, 10, 10}, 1.0F, sink);
    if (!expect(same_order(order, {1, 2}), "hooks paint in registration order") ||
        !expect(first.calls == 1 && second.calls == 1, "each hook paints once")) {
        return false;
    }
    return true;
}

bool test_mux_remove() {
    std::vector<int> order;
    RecordingHook first(order, 1);
    RecordingHook middle(order, 2);
    RecordingHook last(order, 3);
    RecordingHook absent(order, 4);
    PaintHookMux mux;
    Node node(1);
    node.set_bounds({0, 0, 10, 10});
    NullSink sink;

    (void)mux.add(first);
    (void)mux.add(middle);
    (void)mux.add(last);

    if (!expect(mux.remove(middle), "removing a registered hook succeeds") ||
        !expect(mux.size() == 2, "remove drops one hook") ||
        !expect(!mux.remove(absent), "removing an absent hook returns false") ||
        !expect(!mux.remove(middle), "removing twice returns false")) {
        return false;
    }

    mux.paint_node_content(node, Rect{0, 0, 10, 10}, 1.0F, sink);
    if (!expect(same_order(order, {1, 3}), "removing the middle keeps the rest in order") ||
        !expect(middle.calls == 0, "a removed hook never paints")) {
        return false;
    }
    return true;
}

bool test_mux_empty_and_direct() {
    std::vector<int> order;
    RecordingHook registered(order, 1);
    RecordingHook direct(order, 2);
    PaintHookMux mux;
    Node node(1);
    node.set_bounds({0, 0, 10, 10});
    NullSink sink;

    // Nothing registered or installed: forwards nothing and does not crash.
    mux.paint_node_content(node, Rect{0, 0, 10, 10}, 1.0F, sink);
    if (!expect(order.empty(), "an empty mux forwards nothing")) {
        return false;
    }

    (void)mux.add(registered);
    mux.set_direct(&direct);
    mux.paint_node_content(node, Rect{0, 0, 10, 10}, 1.0F, sink);
    if (!expect(same_order(order, {1, 2}), "the direct hook paints after registered hooks") ||
        !expect(mux.direct() == &direct, "the direct hook is observable")) {
        return false;
    }

    order.clear();
    mux.set_direct(nullptr);
    mux.paint_node_content(node, Rect{0, 0, 10, 10}, 1.0F, sink);
    if (!expect(same_order(order, {1}), "clearing the direct hook leaves only registered hooks")) {
        return false;
    }
    return true;
}

bool test_pipeline_hooks() {
    Node root(1);
    root.set_bounds({0, 0, 50, 50});
    FixedStyles styles;
    styles.set(1, styled({{"background-color", "#101010"}}));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{50, 50}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    // Pin the direct composition: the cache and cull are covered by their own tests.
    FramePipelineConfig config;
    config.paint_cache = false;
    config.cull_paint = false;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty, config);

    std::vector<int> order;
    RecordingHook registered(order, 1);
    RecordingHook direct(order, 2);
    (void)pipeline.add_node_paint_hook(registered);
    pipeline.set_node_paint_hook(&direct);

    NullSink sink;
    const FramePaint first = pipeline.paint_frame(root, styles, sink, true);
    if (!expect(first.painted, "a forced paint runs") ||
        !expect(same_order(order, {1, 2}),
                "the pipeline paints registered hooks then the direct hook") ||
        !expect(registered.calls == 1 && direct.calls == 1, "both pipeline hooks fired")) {
        return false;
    }

    if (!expect(pipeline.remove_node_paint_hook(registered),
                "the pipeline removes a registered hook")) {
        return false;
    }
    order.clear();
    const FramePaint second = pipeline.paint_frame(root, styles, sink, true);
    if (!expect(second.painted, "the second forced paint runs") ||
        !expect(same_order(order, {2}), "only the direct hook remains after removal")) {
        return false;
    }

    // A single direct hook (the legacy path) still paints exactly once.
    pipeline.set_node_paint_hook(nullptr);
    order.clear();
    (void)pipeline.paint_frame(root, styles, sink, true);
    if (!expect(order.empty(), "clearing the direct hook leaves no content hook")) {
        return false;
    }
    return true;
}

} // namespace

int main() {
    if (!test_mux_forwards_in_add_order() || !test_mux_remove() || !test_mux_empty_and_direct() ||
        !test_pipeline_hooks()) {
        return 1;
    }
    return 0;
}
