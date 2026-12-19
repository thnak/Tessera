// SPDX-License-Identifier: MIT

// `list-style-image` (issue #1037, docs/design/list-style-image.md): the value grammar, the
// `list-style` shorthand, and the marker image painted outside and inside, with the fallback to the
// type when the context reports the asset unavailable.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/list_marker_inside.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/text/list_style.hpp"

#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace style = tessera::ui::style;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "list_style_image: " << message << "\n";
        ++failures;
    }
    return condition;
}

void test_grammar() {
    const auto asset = [](std::string_view value) {
        const auto parsed = style::parse_list_style_image(value);
        return parsed ? parsed->asset : std::string("<rejected>");
    };
    expect(asset("none").empty(), "none is an empty asset");
    expect(asset(" NONE ").empty(), "none is case-insensitive");
    expect(asset("url(Dot.png)") == "Dot.png", "an unquoted url keeps its case");
    expect(asset("URL( \"a b.png\" )") == "a b.png", "a double-quoted url may hold a space");
    expect(asset("url('x.svg')") == "x.svg", "a single-quoted url");
    expect(asset("url()") == "<rejected>", "an empty url");
    expect(asset("url(a b)") == "<rejected>", "an unquoted url with a space");
    expect(asset("url(a.png) url(b.png)") == "<rejected>", "two urls");
    expect(asset("image-set(\"a.png\" 1x)") == "<rejected>", "image-set()");
    expect(asset("linear-gradient(red, blue)") == "<rejected>", "a gradient");
    expect(asset("disc") == "<rejected>", "a type keyword");
}

std::string value_of(const std::vector<style::Declaration>& declarations, std::string_view name) {
    for (const style::Declaration& declaration : declarations) {
        if (declaration.property == name) {
            return declaration.value;
        }
    }
    return "<unset>";
}

void test_shorthand() {
    const style::PropertyRegistry registry;
    {
        const auto result =
            registry.expand(style::Declaration{"list-style", "url(Dot.png)", false, 0});
        expect(result.diagnostics.empty(), "a url shorthand has no diagnostic");
        expect(value_of(result.declarations, "list-style-image") == "url(Dot.png)",
               "the url sets the image and keeps its case");
        expect(value_of(result.declarations, "list-style-type") == "disc", "the type resets");
    }
    {
        const auto result =
            registry.expand(style::Declaration{"list-style", "square inside url(a.png)", false, 0});
        expect(result.diagnostics.empty(), "all three components");
        expect(value_of(result.declarations, "list-style-type") == "square", "type");
        expect(value_of(result.declarations, "list-style-position") == "inside", "position");
        expect(value_of(result.declarations, "list-style-image") == "url(a.png)", "image");
    }
    {
        const auto result = registry.expand(style::Declaration{"list-style", "square", false, 0});
        expect(value_of(result.declarations, "list-style-image") == "none",
               "an omitted image resets to none");
    }
    for (const char* bad : {"url(a.png) url(b.png)", "url()", "image-set(\"a.png\" 1x)"}) {
        const auto result = registry.expand(style::Declaration{"list-style", bad, false, 0});
        expect(!result.diagnostics.empty() && result.declarations.empty(),
               std::string("rejected: ") + bad);
    }
    {
        const auto result =
            registry.expand(style::Declaration{"list-style-image", "url(x)", false, 0});
        expect(result.diagnostics.empty() &&
                   value_of(result.declarations, "list-style-image") == "url(x)",
               "the longhand passes through");
    }
}

class Styles final : public StyleProvider {
public:
    void set(NodeId id, std::initializer_list<std::pair<const char*, const char*>> values) {
        style::ComputedStyle computed;
        for (const auto& [property, value] : values) {
            computed.set(property, value);
        }
        styles_[id] = std::move(computed);
    }
    style::ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? style::ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, style::ComputedStyle> styles_;
};

class Recorder final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color&) override {
        shapes.push_back(rect);
    }
    void fill_rounded_rect(const Rect& rect, const Color&, float) override {
        shapes.push_back(rect);
    }
    void push_clip(const RoundedClip&) override {}
    void pop_clip() override {}
    void draw_text(const TextDraw& run) override {
        texts.emplace_back(std::string(run.text), run.rect);
    }
    void draw_image(const ImageDraw& draw) override {
        images.emplace_back(std::string(draw.asset), draw.rect);
    }
    std::vector<Rect> shapes;
    std::vector<std::pair<std::string, Rect>> texts;
    std::vector<std::pair<std::string, Rect>> images;
};

struct Item {
    std::unique_ptr<Node> item;
    Styles styles;
    Node* text = nullptr;
};

Item make_item(const char* type, const char* position, const char* image, bool with_text) {
    Item result;
    result.item = std::make_unique<Node>(1);
    result.item->set_bounds({40, 0, 160, 40});
    result.item->set_role("listitem");
    const auto props = {std::pair<const char*, const char*>{"font-size", "16"},
                        {"color", "#000000"},
                        {"list-style-type", type},
                        {"list-style-position", position},
                        {"list-style-image", image}};
    result.styles.set(1, props);
    if (with_text) {
        auto text = std::make_unique<Node>(2);
        text->set_element_kind("Text");
        text->set_bounds({0, 0, 160, 20});
        tessera::ui::PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = "first";
        text->set_paint_data(std::move(data));
        result.text = text.get();
        result.item->add_child(std::move(text));
        result.styles.set(2, props);
    }
    return result;
}

bool only_dot(const void*, std::string_view asset) {
    return asset == "dot.png";
}

void test_outside() {
    {
        Item list = make_item("disc", "outside", "url(dot.png)", false);
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, PaintContext{});
        expect(sink.images.size() == 1 && sink.images[0].first == "dot.png",
               "the image is drawn as the marker");
        expect(sink.shapes.empty(), "and replaces the type's shape");
        if (!sink.images.empty()) {
            const Rect& box = sink.images[0].second;
            expect(box.x + box.width <= 40.0f, "outside: the image sits before the item");
            expect(box.width == 16.0f && box.height == 16.0f, "a 1em square");
        }
    }
    {
        Item list = make_item("none", "outside", "url(dot.png)", false);
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, PaintContext{});
        expect(sink.images.size() == 1, "an image draws even when the type is none");
    }
    {
        Item list = make_item("disc", "outside", "url(missing.png)", false);
        Recorder sink;
        PaintContext context;
        context.marker_image_available = &only_dot;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, context);
        expect(sink.images.empty() && sink.shapes.size() == 1,
               "an unavailable image falls back to the type");
    }
    {
        Item list = make_item("none", "outside", "url(missing.png)", false);
        Recorder sink;
        PaintContext context;
        context.marker_image_available = &only_dot;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, context);
        expect(sink.images.empty() && sink.shapes.empty(), "no image and no type draws nothing");
    }
    {
        Item list = make_item("disc", "outside", "none", false);
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, PaintContext{});
        expect(sink.images.empty() && sink.shapes.size() == 1, "none keeps the type");
    }
}

void test_inside() {
    const float box = 16.0f * (1.0f + 0.55f);
    {
        Item list = make_item("disc", "inside", "url(dot.png)", true);
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, PaintContext{});
        expect(sink.images.size() == 1 && sink.shapes.empty(), "the image is the inside marker");
        if (!sink.images.empty()) {
            const Rect& image = sink.images[0].second;
            expect(image.x >= 40.0f && image.x + image.width <= 40.0f + box,
                   "the image sits inside the first line's box");
        }
        if (!sink.texts.empty()) {
            expect(sink.texts[0].second.x >= 40.0f + box - 1.0f,
                   "the text starts after the image box");
        }
        const auto marker =
            tessera::ui::paint::inside_marker(*list.text, list.styles, nullptr, nullptr);
        expect(marker && marker->width >= box && marker->width < box + 0.07f &&
                   marker->image == "dot.png",
               "layout reserves the image box");
    }
    {
        Item list = make_item("decimal", "inside", "url(missing.png)", true);
        Recorder sink;
        PaintContext context;
        context.marker_image_available = &only_dot;
        tessera::ui::paint::paint_scene(*list.item, list.styles, sink, context);
        expect(sink.images.empty(), "an unavailable image is not drawn");
        expect(!sink.texts.empty() && sink.texts[0].first == "1. ",
               "the type's counter is drawn in its place");
    }
}

} // namespace

int main() {
    test_grammar();
    test_shorthand();
    test_outside();
    test_inside();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
