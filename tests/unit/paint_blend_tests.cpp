// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` in the paint pass (Compositing 1 section 5): a non-`normal` mode isolates the
// node (whatever `isolate_group_opacity` says, leaf or container) and the mode rides in the
// layer's push; `normal`, a sink without layers and an invalid keyword paint exactly as before.
// A blended node is never per-node paint-cached, and its layer replays from a subtree draw list
// with the mode intact.

#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace gpu = tessera::rendering::gpu;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::NodeId;
using namespace tessera::ui::paint;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_blend: " << message << "\n";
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

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

void clear_tree(Node& node) {
    node.clear_dirty(Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

const char* blend_name(gpu::LayerBlendMode mode) {
    switch (mode) {
    case gpu::LayerBlendMode::Multiply:
        return "multiply";
    case gpu::LayerBlendMode::Screen:
        return "screen";
    case gpu::LayerBlendMode::Difference:
        return "difference";
    case gpu::LayerBlendMode::Normal:
    default:
        return "normal";
    }
}

// Logs fills and layer push/pop with the layer's opacity and blend mode.
class LogSink final : public PaintSink {
public:
    explicit LogSink(bool layers)
        : layers_(layers) {}
    void fill_rect(const Rect&, const Color& color) override {
        log.push_back("fill(" + std::to_string(std::lround(color.a * 100.0f)) + ")");
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fill_rect(rect, color);
    }
    [[nodiscard]] bool supports_layers() const override {
        return layers_;
    }
    void push_layer(const LayerDraw& layer) override {
        log.push_back("push(" + std::to_string(std::lround(layer.opacity * 100.0f)) + "," +
                      blend_name(layer.blend) + ")");
    }
    void pop_layer() override {
        log.push_back("pop");
    }
    std::vector<std::string> log;

private:
    bool layers_ = false;
};

using Log = std::vector<std::string>;

// root(1) white; node(2) green at (10,10) 60x60 with the given blend mode and opacity, one red
// child(3), and a leaf(4) sibling with the same mode.
struct Scene {
    Node root{1};
    StubStyles styles;

    explicit Scene(const char* mode = "multiply", const char* opacity = "1") {
        root.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
        auto node = std::make_unique<Node>(2);
        node->set_bounds({10.0f, 10.0f, 60.0f, 60.0f});
        auto child = std::make_unique<Node>(3);
        child->set_bounds({0.0f, 0.0f, 30.0f, 30.0f});
        node->add_child(std::move(child));
        auto leaf = std::make_unique<Node>(4);
        leaf->set_bounds({70.0f, 70.0f, 20.0f, 20.0f});
        root.add_child(std::move(node));
        root.add_child(std::move(leaf));
        styles.set(1, styled({{"background-color", "#ffffff"}}));
        restyle(mode, opacity);
        styles.set(3, styled({{"background-color", "#ff0000"}}));
        clear_tree(root);
    }
    void restyle(const char* mode, const char* opacity = "1") {
        styles.set(2, styled({{"background-color", "#00ff00"},
                              {"opacity", opacity},
                              {"mix-blend-mode", mode}}));
        styles.set(4, styled({{"background-color", "#0000ff"}, {"mix-blend-mode", mode}}));
    }
};

bool dump(const Log& log) {
    for (const auto& entry : log) {
        tessera::testing::err() << "  " << entry;
    }
    tessera::testing::err() << "\n";
    return false;
}

bool blended_node_isolates() {
    Scene scene("multiply");
    LogSink sink(true);
    paint_scene(scene.root, scene.styles, sink);
    // The blended container and the blended leaf each isolate; the child paints inside.
    const Log want{"fill(100)", "push(100,multiply)", "fill(100)", "fill(100)",
                   "pop",       "push(100,multiply)", "fill(100)", "pop"};
    return sink.log == want ||
           (expect(false, "a blended node paints as one isolated layer"), dump(sink.log));
}

bool blend_composes_with_opacity() {
    Scene scene("difference", "0.5");
    LogSink sink(true);
    paint_scene(scene.root, scene.styles, sink);
    return expect(sink.log.size() == 8 && sink.log[1] == "push(50,difference)",
                  "the node's opacity moves to the layer like a mask's");
}

bool normal_paints_no_layer() {
    bool ok = true;
    for (const char* value : {"normal", "bogus", ""}) {
        Scene scene(value);
        LogSink sink(true);
        paint_scene(scene.root, scene.styles, sink);
        const Log want{"fill(100)", "fill(100)", "fill(100)", "fill(100)"};
        ok = expect(sink.log == want, "normal/invalid paints no layer") && ok;
    }
    return ok;
}

bool sink_without_layers_is_flat() {
    Scene scene("multiply");
    LogSink sink(false);
    paint_scene(scene.root, scene.styles, sink);
    const Log want{"fill(100)", "fill(100)", "fill(100)", "fill(100)"};
    return expect(sink.log == want, "a sink without layers paints the blend flat");
}

bool blend_survives_no_stale_record() {
    Scene scene("normal");
    PaintCache cache;
    PaintContext context;
    context.paint_cache = &cache;
    LogSink first(true);
    paint_scene(scene.root, scene.styles, first, context);
    clear_tree(scene.root);

    scene.restyle("multiply");
    scene.root.children()[0]->mark_dirty(Dirty::Style);
    scene.root.children()[1]->mark_dirty(Dirty::Style);
    LogSink second(true);
    paint_scene(scene.root, scene.styles, second, context);
    clear_tree(scene.root);
    LogSink third(true);
    paint_scene(scene.root, scene.styles, third, context);

    const Log want{"fill(100)", "push(100,multiply)", "fill(100)", "fill(100)",
                   "pop",       "push(100,multiply)", "fill(100)", "pop"};
    return expect(second.log == want, "the dirty node paints its new blend") &&
           expect(third.log == want, "the next clean frame still blends, not a stale record");
}

bool subtree_list_replays_the_blend() {
    LogSink live(true);
    PaintCache::Recorder recorder(live, true);
    recorder.push_layer(
        LayerDraw{{0.0f, 0.0f, 10.0f, 10.0f}, 1.0f, {}, gpu::LayerBlendMode::Screen});
    recorder.fill_rect({0.0f, 0.0f, 10.0f, 10.0f}, Color{1.0f, 0.0f, 0.0f, 1.0f});
    recorder.pop_layer();
    const PaintRecord record = recorder.finish();
    const Log want{"push(100,screen)", "fill(100)", "pop"};
    bool ok = expect(live.log == want, "the live target saw the blended layer once");

    LogSink replayed(true);
    replay_paint_ops(record.ops, record.gradients(), replayed);
    ok = expect(replayed.log == want, "the recorded blend replays with its mode") && ok;
    return ok;
}

} // namespace

int main() {
    const bool ok = blended_node_isolates() && blend_composes_with_opacity() &&
                    normal_paints_no_layer() && sink_without_layers_is_flat() &&
                    blend_survives_no_stale_record() && subtree_list_replays_the_blend();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "paint_blend: ok\n";
    return 0;
}
