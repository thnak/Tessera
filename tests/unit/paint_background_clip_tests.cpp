// SPDX-License-Identifier: MIT
//
// `background-image: url()`, `mask-image: url()` and `background-clip: text` in the paint pass: the
// emission order, the fallbacks, the per-node cache and the declaration grammar. Pixels are in
// tests/gpu/text/paint_background_clip_tests.cpp.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/property_value_validation.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using namespace tessera::ui::paint;
using tessera::ui::style::ComputedStyle;
using Log = std::vector<std::string>;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_background_clip: " << message << "\n";
    }
    return condition;
}

bool expect_log(const Log& log, const Log& want, const char* message) {
    if (log == want) {
        return true;
    }
    for (const auto& entry : log) {
        tessera::testing::err() << "  " << entry;
    }
    tessera::testing::err() << "\n";
    return expect(false, message);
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

class LogSink final : public PaintSink {
public:
    bool layers = true;
    bool mask = true;
    void fill_rect(const Rect&, const Color&) override {
        log.push_back("fill");
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        log.push_back("fill");
    }
    void fill_linear_gradient(const GradientDraw&) override {
        log.push_back("grad");
    }
    void draw_text(const TextDraw& run) override {
        log.push_back("text(" + std::string(run.text) + "," +
                      std::to_string(std::lround(run.color.r * 100.0f)) + "," +
                      std::to_string(std::lround(run.color.a * 100.0f)) + ")");
    }
    void draw_image(const ImageDraw& draw) override {
        log.push_back("image(" + std::string(draw.asset) + "," +
                      std::to_string(static_cast<int>(draw.fit)) + "," +
                      std::to_string(std::lround(draw.rect.width)) + ")");
    }
    [[nodiscard]] bool supports_layers() const override {
        return layers;
    }
    void push_layer(const LayerDraw&) override {
        log.push_back("push");
    }
    void pop_layer() override {
        log.push_back("pop");
    }
    [[nodiscard]] bool begin_layer_mask() override {
        log.push_back(mask ? "mask{" : "mask?");
        return mask;
    }
    void end_layer_mask() override {
        log.push_back("}");
    }
    Log log;
};

struct Scene {
    Node root{1};
    StubStyles styles;

    explicit Scene(ComputedStyle style) {
        root.set_bounds({0.0f, 0.0f, 200.0f, 60.0f});
        PaintData data;
        data.text = "Hi";
        root.set_paint_data(std::move(data));
        styles.set(1, std::move(style));
        root.clear_dirty(Dirty::All);
    }
    Log paint(bool layers = true, bool mask = true, PaintCache* cache = nullptr) {
        LogSink sink;
        sink.layers = layers;
        sink.mask = mask;
        PaintContext context;
        context.paint_cache = cache;
        (void)paint_scene(root, styles, sink, context);
        return sink.log;
    }
};

constexpr const char* kRamp = "linear-gradient(90deg, #ff0000, #0000ff)";

// The glyph mask is opaque white whatever `color` says; `color: transparent` draws no second run.
bool clipped_background_is_masked_by_the_glyphs() {
    Scene scene(styled({{"background-color", "#00ff00"},
                        {"background-image", kRamp},
                        {"background-clip", "text"},
                        {"color", "transparent"}}));
    const Log want{"push", "fill", "grad", "mask{", "text(Hi,100,100)", "}", "pop"};
    return expect_log(scene.paint(), want, "background, glyph mask, no visible text");
}

bool visible_text_paints_over_the_clip() {
    Scene scene(styled(
        {{"background-color", "#00ff00"}, {"background-clip", "text"}, {"color", "#000000"}}));
    const Log want{"push", "fill", "mask{", "text(Hi,100,100)", "}", "pop", "text(Hi,0,100)"};
    return expect_log(scene.paint(), want, "an opaque text colour paints over the background");
}

bool url_image_paints_and_is_clipped() {
    Scene scene(styled({{"background-image", "url(photos/Banff.jpg)"},
                        {"background-size", "cover"},
                        {"background-clip", "text"},
                        {"color", "transparent"}}));
    const std::string cover = std::to_string(static_cast<int>(ImageFit::Cover));
    const Log want{"push",  "image(photos/Banff.jpg," + cover + ",200)",
                   "mask{", "text(Hi,100,100)",
                   "}",     "pop"};
    return expect_log(scene.paint(), want, "a url() background keeps its case and covers the box");
}

bool url_image_without_clip_and_with_a_size_tiles() {
    Scene scene(styled({{"background-image", "url(a.png)"},
                        {"background-size", "100px 60px"},
                        {"color", "transparent"}}));
    const std::string fill = std::to_string(static_cast<int>(ImageFit::Fill));
    const Log want{"image(a.png," + fill + ",100)", "image(a.png," + fill + ",100)"};
    return expect_log(scene.paint(), want, "a px size repeats across the box, with no layer");
}

// `mask-image: url()`: the image is drawn into the layer's mask, placed like a `url()` background.
bool url_mask_draws_the_image_into_the_mask() {
    const std::string none = std::to_string(static_cast<int>(ImageFit::None));
    const std::string fill = std::to_string(static_cast<int>(ImageFit::Fill));
    Scene whole(styled({{"background-color", "#00ff00"}, {"mask-image", "url(Masks/Fade.png)"}}));
    bool ok = expect_log(whole.paint(),
                         {"push", "fill", "text(Hi,0,100)", "mask{",
                          "image(Masks/Fade.png," + none + ",200)", "}", "pop"},
                         "a url() mask keeps its case and is drawn into the mask");
    Scene tiled(styled(
        {{"mask-image", "url(a.png)"}, {"mask-size", "100px 60px"}, {"color", "transparent"}}));
    const std::string tile = "image(a.png," + fill + ",100)";
    ok = expect_log(tiled.paint(), {"push", "mask{", tile, tile, "}", "pop"},
                    "a px mask-size repeats the image") &&
         ok;
    PaintCache cache;
    const Log first = tiled.paint(true, true, &cache);
    ok = expect_log(tiled.paint(true, true, &cache), first, "a cached frame masks the same") && ok;
    ok =
        expect_log(tiled.paint(false), {}, "no layers: nothing is masked and no image drawn") && ok;
    return ok;
}

// The prefixed shorthand of a single url(), as web code ships it.
bool url_mask_from_the_shorthand() {
    const auto sheet =
        tessera::ui::style::compile_stylesheet(".t { -webkit-mask: url(icons/Plane.png) center / "
                                               "contain no-repeat; color: transparent; }");
    Node root(1);
    root.set_element_kind("p");
    root.set_class_name("t");
    root.set_bounds({0.0f, 0.0f, 200.0f, 60.0f});
    tessera::ui::style::SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    sync_scene_style(root, styles);
    LogSink sink;
    (void)paint_scene(root, styles, sink);
    const std::string contain = std::to_string(static_cast<int>(ImageFit::Contain));
    return expect_log(sink.log,
                      {"push", "mask{", "image(icons/Plane.png," + contain + ",200)", "}", "pop"},
                      "the mask shorthand takes one url()");
}

bool degraded_sinks_paint_unclipped() {
    const auto style = styled(
        {{"background-color", "#00ff00"}, {"background-clip", "text"}, {"color", "transparent"}});
    Scene scene(style);
    bool ok = expect_log(scene.paint(false), {"fill"}, "no layers: the background is unclipped");
    ok = expect_log(scene.paint(true, false), {"push", "fill", "mask?", "pop"},
                    "a refused mask stays balanced") &&
         ok;
    return ok;
}

// A partial repaint goes through the damage sink: the layer and its glyph mask must survive it, or
// the clipped background turns into a solid block.
bool damage_replay_keeps_the_clip() {
    Scene scene(styled(
        {{"background-color", "#00ff00"}, {"background-clip", "text"}, {"color", "transparent"}}));
    LogSink target;
    const std::vector<tessera::rendering::rhi::Scissor> regions{{0, 0, 20u, 20u}};
    ClippedPaintSink clipped(target, regions);
    (void)paint_scene(scene.root, scene.styles, clipped);
    return expect_log(target.log, {"push", "fill", "mask{", "text(Hi,100,100)", "}", "pop"},
                      "a partial repaint is masked like a full one");
}

bool never_kept_as_a_per_node_record() {
    Scene scene(styled(
        {{"background-color", "#00ff00"}, {"background-clip", "text"}, {"color", "transparent"}}));
    PaintCache cache;
    const Log first = scene.paint(true, true, &cache);
    return expect_log(scene.paint(true, true, &cache), first, "a cached frame paints the same");
}

// The same declarations through a compiled stylesheet, as an app ships them: the prefixed alias,
// the shorthand before the longhand and a `var()` url().
bool from_a_compiled_stylesheet() {
    const auto sheet = tessera::ui::style::compile_stylesheet(
        ".t { --photo: url(photos/Banff.jpg); background: #00ff00; background-image: var(--photo);"
        "     background-size: cover; -webkit-background-clip: text; color: transparent; }");
    Node root(1);
    root.set_element_kind("p");
    root.set_class_name("t");
    root.set_bounds({0.0f, 0.0f, 200.0f, 60.0f});
    PaintData data;
    data.text = "Hi";
    root.set_paint_data(std::move(data));
    tessera::ui::style::SceneStyleTree tree(root);
    SceneStyleProvider styles(sheet, tree);
    sync_scene_style(root, styles);
    LogSink sink;
    (void)paint_scene(root, styles, sink);
    const std::string cover = std::to_string(static_cast<int>(ImageFit::Cover));
    const Log want{
        "push", "fill", "image(photos/Banff.jpg," + cover + ",200)", "mask{", "text(Hi,100,100)",
        "}",    "pop"};
    return expect_log(sink.log, want, "a compiled stylesheet paints the clipped image");
}

bool declarations() {
    using namespace tessera::ui::style;
    const auto registry = PropertyRegistry{};
    const auto accepts = [](const char* property, const char* value) {
        std::vector<StyleDiagnostic> out;
        const bool kept =
            validate_property_value(Declaration{property, value, false, 0}, property, out);
        return kept && out.empty();
    };
    bool ok = expect(accepts("background-clip", "text"), "text is accepted");
    ok = expect(accepts("background-clip", "border-box"), "border-box is accepted") && ok;
    ok = expect(!accepts("background-clip", "padding-box"), "padding-box is refused") && ok;
    ok = expect(accepts("background-image", "url('a b.png')"), "one url() is accepted") && ok;
    ok = expect(!accepts("background-image", "url(a.png), linear-gradient(red, blue)"),
                "a url() mixed with gradients is diagnosed") &&
         ok;
    ok = expect(accepts("mask-image", "url(a.png)"), "mask-image takes one url()") && ok;
    ok = expect(!accepts("mask-image", "url(a.png), linear-gradient(red, blue)"),
                "a url() mask mixed with gradients is diagnosed") &&
         ok;
    const auto expanded = registry.expand(Declaration{"-webkit-background-clip", "text", false, 0});
    ok = expect(expanded.declarations.size() == 1 &&
                    expanded.declarations[0].property == "background-clip",
                "the prefixed spelling is an alias") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = clipped_background_is_masked_by_the_glyphs();
    ok = visible_text_paints_over_the_clip() && ok;
    ok = url_image_paints_and_is_clipped() && ok;
    ok = url_image_without_clip_and_with_a_size_tiles() && ok;
    ok = url_mask_draws_the_image_into_the_mask() && ok;
    ok = url_mask_from_the_shorthand() && ok;
    ok = degraded_sinks_paint_unclipped() && ok;
    ok = damage_replay_keeps_the_clip() && ok;
    ok = never_kept_as_a_per_node_record() && ok;
    ok = from_a_compiled_stylesheet() && ok;
    ok = declarations() && ok;
    return ok ? 0 : 1;
}
