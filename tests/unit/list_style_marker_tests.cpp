// SPDX-License-Identifier: MIT

// Painted-marker behavior split out of `list_style_tests.cpp` for the source-size budget: the
// `::marker` pseudo-element slot and `display: list-item` marker generation (issue #1005:
// colour/content overrides against the item-colour fallback, `content: none`) and the
// numbering-attributes paint checks. Shares the paint fixtures with `list_style_tests.cpp`.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/text/font_features.hpp"

#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace style = tessera::ui::style;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "list_style_marker: " << message << "\n";
        ++failures;
    }
    return condition;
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
    // The `::marker` style for `id` (issue #1005); absent means no rule matched, so the marker
    // keeps the element's style.
    void set_marker(NodeId id, std::initializer_list<std::pair<const char*, const char*>> values) {
        style::ComputedStyle computed;
        for (const auto& [property, value] : values) {
            computed.set(property, value);
        }
        markers_[id] = std::move(computed);
    }
    // The resolved `content` text the marker's `counter()`/`::marker` content produces.
    void set_marker_content(NodeId id, std::string text) {
        marker_content_[id] = std::move(text);
    }
    style::ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? style::ComputedStyle{} : found->second;
    }
    std::optional<style::ComputedStyle>
    compute_pseudo_element(const Node& node, std::string_view element,
                           const style::ComputedStyle&) override {
        if (element != "marker") {
            return std::nullopt;
        }
        const auto found = markers_.find(node.id());
        if (found == markers_.end()) {
            return std::nullopt;
        }
        // The real pseudo style inherits the element's computed style; the stub merges it so a
        // marker override does not drop `list-style-type` and the font.
        style::ComputedStyle merged;
        if (const auto base = styles_.find(node.id()); base != styles_.end()) {
            merged = base->second;
        }
        for (const auto& [property, value] : found->second.properties()) {
            merged.set(std::string(property), std::string(value));
        }
        return merged;
    }
    std::optional<std::string> marker_content(const Node& node, std::string_view) override {
        const auto found = marker_content_.find(node.id());
        return found == marker_content_.end() ? std::nullopt
                                              : std::optional<std::string>(found->second);
    }
    void set_feature_values(style::FontFeatureValuesTable table) {
        feature_values_ = std::move(table);
    }
    const style::FontFeatureValuesTable* font_feature_values() const override {
        return feature_values_.empty() ? nullptr : &feature_values_;
    }

private:
    std::map<NodeId, style::ComputedStyle> styles_;
    std::map<NodeId, style::ComputedStyle> markers_;
    std::map<NodeId, std::string> marker_content_;
    style::FontFeatureValuesTable feature_values_;
};

std::uint32_t feature_value(tessera::ui::text::FontFeaturesId id, const char (&tag)[5]) {
    const tessera::ui::text::FontFeatures features = tessera::ui::text::resolve_font_features(id);
    const std::uint32_t wanted =
        tessera::ui::text::font_feature_tag(tag[0], tag[1], tag[2], tag[3]);
    for (std::size_t i = 0; i < features.count; ++i) {
        if (features.items[i].tag == wanted) {
            return features.items[i].value;
        }
    }
    return 0xFFFFFFFFU;
}

class Recorder final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        shapes.emplace_back('s', rect, color);
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        shapes.emplace_back('d', rect, color);
    }
    void fill_rounded_ring(const Rect& rect, const Color& color, float, float) override {
        shapes.emplace_back('c', rect, color);
    }
    void push_clip(const RoundedClip&) override {}
    void pop_clip() override {}
    void draw_text(const TextDraw& run) override {
        texts.emplace_back(std::string(run.text), run.rect);
        text_colors.push_back(run.color);
        text_features.push_back(run.features);
    }
    std::vector<std::tuple<char, Rect, Color>> shapes;
    std::vector<std::pair<std::string, Rect>> texts;
    std::vector<Color> text_colors;
    std::vector<tessera::ui::text::FontFeaturesId> text_features;
};

// A list View (200x100 at 0,0) holding three items of 20px; the second one is not a list item when
// `middle_role` is empty.
struct List {
    std::unique_ptr<Node> root;
    Styles styles;
};

List make_list(const char* type, const char* middle_role = "listitem") {
    List list;
    list.root = std::make_unique<Node>(1);
    list.root->set_bounds({0, 0, 200, 100});
    for (NodeId id = 2; id <= 4; ++id) {
        auto item = std::make_unique<Node>(id);
        item->set_bounds({40, static_cast<float>((id - 2) * 20), 160, 20});
        item->set_role(id == 3 ? middle_role : "listitem");
        list.root->add_child(std::move(item));
        list.styles.set(id, {{"font-size", "16"}, {"color", "#000000"}, {"list-style-type", type}});
    }
    list.styles.set(1, {{"width", "200"}, {"height", "100"}});
    return list;
}

// `ol start`, `reversed` and `li value` arrive as aria-start, aria-reversed and aria-value.
std::vector<std::string>
numbered(const char* type, std::initializer_list<std::pair<const char*, const char*>> list_attrs,
         std::initializer_list<std::pair<int, const char*>> item_values = {}) {
    List list = make_list(type);
    for (const auto& [name, value] : list_attrs) {
        list.root->set_aria(name, value);
    }
    for (const auto& [index, value] : item_values) {
        list.root->children()[static_cast<std::size_t>(index)]->set_aria("aria-value", value);
    }
    Recorder sink;
    tessera::ui::paint::paint_scene(*list.root, list.styles, sink, PaintContext{});
    std::vector<std::string> out;
    for (const auto& text : sink.texts) {
        out.push_back(text.first);
    }
    return out;
}

void test_numbering_attributes() {
    using V = std::vector<std::string>;
    expect(numbered("decimal", {{"aria-start", "5"}}) == V{"5. ", "6. ", "7. "}, "start");
    expect(numbered("decimal", {{"aria-reversed", "true"}}) == V{"3. ", "2. ", "1. "},
           "reversed counts down from the item count");
    expect(numbered("decimal", {{"aria-reversed", "true"}, {"aria-start", "10"}}) ==
               V{"10. ", "9. ", "8. "},
           "reversed with start");
    expect(numbered("decimal", {{"aria-reversed", "false"}}) == V{"1. ", "2. ", "3. "},
           "reversed=false is not reversed");
    expect(numbered("decimal", {{"aria-start", "0"}}) == V{"0. ", "1. ", "2. "}, "start zero");
    expect(numbered("decimal", {{"aria-start", "-1"}}) == V{"-1. ", "0. ", "1. "},
           "negative start");
    expect(numbered("lower-alpha", {{"aria-start", "0"}}) == V{"0. ", "a. ", "b. "},
           "alphabetic below one is decimal");
    expect(numbered("decimal", {{"aria-start", "x"}}) == V{"1. ", "2. ", "3. "},
           "an invalid start is ignored");
    expect(numbered("decimal", {}, {{1, "10"}}) == V{"1. ", "10. ", "11. "},
           "an item value resets the counter for the rest");
    expect(numbered("decimal", {{"aria-reversed", "true"}}, {{1, "7"}}) == V{"3. ", "7. ", "6. "},
           "a value inside a reversed list counts down from it");
    {
        tessera::ui::paint::PaintCacheSignature first;
        tessera::ui::paint::PaintCacheSignature second;
        first.list_item = true;
        second.list_item = false;
        expect(!tessera::ui::paint::same_paint_signature(first, second),
               "an item and a non-item differ even at number 0");
    }
}

void test_marker_pseudo_element() {
    {
        // `::marker { color }` styles only the marker; the item text keeps its own colour.
        List list = make_list("decimal");
        list.styles.set_marker(2, {{"color", "#ff0000"}});
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.root, list.styles, sink, PaintContext{});
        expect(sink.texts.size() == 3, "three markers still draw");
        if (sink.texts.size() == 3) {
            expect(sink.text_colors[0].r == 1.0f && sink.text_colors[0].g == 0.0f,
                   "the first marker takes the ::marker colour");
            expect(sink.text_colors[1].r == 0.0f,
                   "a marker without a ::marker rule keeps the item colour");
            expect(sink.texts[0].first == "1. ", "the marker text is unchanged");
        }
    }
    {
        // `::marker { content: ... }` replaces the type's counter text.
        List list = make_list("decimal");
        list.styles.set_marker(3, {{"content", "counter(step) '. '"}});
        list.styles.set_marker_content(3, "X. ");
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.root, list.styles, sink, PaintContext{});
        expect(sink.texts.size() == 3 && sink.texts[1].first == "X. ",
               "the resolved content replaces the marker text");
        expect(sink.texts[0].first == "1. " && sink.texts[2].first == "3. ",
               "the other markers keep their list-style-type text");
    }
    {
        // `::marker { content: none }` removes that marker.
        List list = make_list("decimal");
        list.styles.set_marker(2, {{"content", "none"}});
        list.styles.set_marker_content(2, "");
        Recorder sink;
        tessera::ui::paint::paint_scene(*list.root, list.styles, sink, PaintContext{});
        expect(sink.texts.size() == 2 && sink.texts[0].first == "2. ",
               "content: none draws no marker for that item");
    }
}

void test_marker_alias_features() {
    // Issue #1011: an outside marker resolves its named `font-variant-alternates` argument
    // against the provider's `@font-feature-values` table.
    List list = make_list("decimal");
    style::FontFeatureValuesTable table;
    table.insert("Fancy", style::FontFeatureValuesKind::Stylistic, "fancy", {2});
    list.styles.set_feature_values(std::move(table));
    for (NodeId id = 2; id <= 4; ++id) {
        list.styles.set(id, {{"font-size", "16"},
                             {"color", "#000000"},
                             {"list-style-type", "decimal"},
                             {"font-family", "Fancy"},
                             {"font-variant-alternates", "stylistic(fancy)"}});
    }
    Recorder sink;
    tessera::ui::paint::paint_scene(*list.root, list.styles, sink, PaintContext{});
    expect(sink.texts.size() == 3 && feature_value(sink.text_features[0], "salt") == 2,
           "the painted outside marker carries the table-resolved feature");
}

void test_display_list_item() {
    // `display: list-item` generates a marker without the listitem role (issue #1005).
    List list;
    list.root = std::make_unique<Node>(1);
    list.root->set_bounds({0, 0, 200, 100});
    auto item = std::make_unique<Node>(2);
    item->set_bounds({40, 0, 160, 20});
    list.root->add_child(std::move(item));
    list.styles.set(1, {{"width", "200"}, {"height", "100"}});
    list.styles.set(2, {{"display", "list-item"},
                        {"list-style-type", "decimal"},
                        {"font-size", "16"},
                        {"color", "#000000"}});
    Recorder sink;
    tessera::ui::paint::paint_scene(*list.root, list.styles, sink, PaintContext{});
    expect(sink.texts.size() == 1 && sink.texts[0].first == "1. ",
           "display: list-item paints a decimal marker");

    // The same node without the display generates nothing.
    list.styles.set(2, {{"display", "block"},
                        {"list-style-type", "decimal"},
                        {"font-size", "16"},
                        {"color", "#000000"}});
    Recorder empty;
    tessera::ui::paint::paint_scene(*list.root, list.styles, empty, PaintContext{});
    expect(empty.texts.empty(), "a block with a list type but no list-item role draws no marker");
}

} // namespace

int main() {
    test_marker_pseudo_element();
    test_marker_alias_features();
    test_numbering_attributes();
    test_display_list_item();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
