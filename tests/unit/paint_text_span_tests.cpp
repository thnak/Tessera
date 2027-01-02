// SPDX-License-Identifier: MIT
//
// Inline-span paint (issue #229): one measured paragraph whose runs are split at span boundaries
// with each span's weight/italic/colour, wrapping across spans, the mixed-weight/colour one-line
// golden transcript, and the painted run rectangles that let the generic hit test make the span the
// click target.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/text/font_features.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::EventType;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintSpan;
using tessera::ui::PaintTextAlign;
using tessera::ui::PaintWrap;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::ComputedStyle;

int failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
    return condition;
}

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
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
    void set_feature_values(tessera::ui::style::FontFeatureValuesTable table) {
        feature_values_ = std::move(table);
    }
    const tessera::ui::style::FontFeatureValuesTable* font_feature_values() const override {
        return feature_values_.empty() ? nullptr : &feature_values_;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
    tessera::ui::style::FontFeatureValuesTable feature_values_;
};

struct RecordedText {
    Rect rect;
    std::string text;
    int font_weight = 0;
    bool italic = false;
    Color color;
    std::optional<float> baseline;
    float font_size = 0.0f;
    tessera::ui::text::FontFeaturesId features{};
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        fills.emplace_back(rect, color);
        order.push_back('f');
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void push_clip(const RoundedClip&) override {}
    void pop_clip() override {}
    void draw_text(const TextDraw& run) override {
        order.push_back('t');
        texts.push_back(RecordedText{run.rect, std::string(run.text), run.font_weight, run.italic,
                                     run.color, run.baseline, run.font_size, run.features});
    }
    std::vector<RecordedText> texts;
    std::vector<std::pair<Rect, Color>> fills;
    std::string order;
};

struct Scene {
    std::unique_ptr<Node> root;
    Node* text = nullptr;
    Node* first_span = nullptr;
    Node* second_span = nullptr;
    StubStyles styles;
};

// Root View (300x100) with a 280x20 Text at (10,20) whose payload carries two spans. The spans are
// child scene nodes; only the parent gets a layout box (the spans start with bounds 0).
Scene make_scene(bool link_role = false) {
    Scene scene;
    scene.root = std::make_unique<Node>(1);
    auto text = std::make_unique<Node>(2);
    scene.text = text.get();
    scene.text->set_bounds({10, 20, 280, 20});
    PaintData payload;
    payload.kind = tessera::ui::PaintKind::Text;
    payload.text = "By continuing you agree to the Terms";
    payload.spans_mut() = {PaintSpan{3, 0, 31}, PaintSpan{4, 31, 36}};
    scene.text->set_paint_data(std::move(payload));
    auto first = std::make_unique<Node>(3);
    scene.first_span = first.get();
    first->set_element_kind("Text");
    auto second = std::make_unique<Node>(4);
    scene.second_span = second.get();
    second->set_element_kind("Text");
    if (link_role) {
        second->set_role("link");
    }
    scene.text->add_child(std::move(first));
    scene.text->add_child(std::move(second));
    scene.root->add_child(std::move(text));
    scene.root->set_bounds({0, 0, 300, 100});
    scene.styles.set(1, styled({{"width", "300"}, {"height", "100"}}));
    scene.styles.set(2,
                     styled({{"font-size", "16"}, {"font-weight", "400"}, {"color", "#000000"}}));
    scene.styles.set(3, styled({{"font-size", "16"}, {"color", "#000000"}}));
    scene.styles.set(4,
                     styled({{"font-size", "16"}, {"font-weight", "700"}, {"color", "#0000ff"}}));
    return scene;
}

// Stub metrics advance = font_size / 2 per byte, so 16 px text advances 8 px per byte.
constexpr float kAdvance = 8.0f;

void test_one_line_golden() {
    Scene scene = make_scene();
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    // The golden: two runs, the link fragment in bold blue, starting where the plain run ends.
    std::string transcript;
    for (const RecordedText& run : sink.texts) {
        transcript += run.text + "@" + std::to_string(static_cast<int>(std::lround(run.rect.x))) +
                      "+" + std::to_string(static_cast<int>(std::lround(run.rect.width))) + "/" +
                      std::to_string(run.font_weight) + "/" +
                      std::to_string(static_cast<int>(std::lround(run.color.b * 255.0f))) + ";";
    }
    expect(transcript == "By continuing you agree to the @10+248/400/0;Terms@258+40/700/255;",
           "mixed weight and color golden: " + transcript);
    expect(sink.texts.size() == 2, "one line emits one run per span");
    if (sink.texts.size() == 2) {
        expect(sink.texts[0].rect.width == 31 * kAdvance, "the plain run advance");
        expect(sink.texts[1].rect.x == 10.0f + 31 * kAdvance,
               "the link run starts at the boundary");
        expect(!sink.texts[0].italic && !sink.texts[1].italic, "upright runs by default");
    }
}

// ADR-059 group A (issue #541): the `mark`, `u`, `s`, `sub` and `sup` defaults reach the paint.
void test_mark_background() {
    Scene scene = make_scene();
    scene.styles.set(
        4, styled({{"font-size", "16"}, {"color", "#000000"}, {"background-color", "#ffff00"}}));
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    expect(sink.fills.size() == 1, "one background fill for the marked span");
    if (sink.fills.size() == 1) {
        const auto& [rect, color] = sink.fills[0];
        expect(rect.x == 10.0f + 31 * kAdvance && rect.width == 5 * kAdvance,
               "the fill covers exactly the span run");
        expect(color.r == 1.0f && color.g == 1.0f && color.b == 0.0f, "the mark colour");
    }
    expect(sink.order == "tft", "the background paints behind its own glyphs: " + sink.order);
}

void test_decoration_and_shift() {
    Scene scene = make_scene();
    scene.styles.set(4, styled({{"font-size", "16"},
                                {"color", "#000000"},
                                {"text-decoration-line", "underline"},
                                {"vertical-align", "sub"}}));
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    expect(sink.fills.size() == 1, "an underlined span draws one rule, the plain run none");
    expect(sink.texts.size() == 2, "both runs are drawn");
    if (sink.texts.size() == 2 && sink.fills.size() == 1) {
        expect(sink.texts[1].rect.y > sink.texts[0].rect.y, "sub lowers its run");
        expect(sink.fills[0].first.x == sink.texts[1].rect.x &&
                   sink.fills[0].first.width == sink.texts[1].rect.width,
               "the rule spans the span run only");
    }
    scene.styles.set(4, styled({{"font-size", "16"},
                                {"color", "#000000"},
                                {"text-decoration-line", "line-through"},
                                {"vertical-align", "super"}}));
    RecordingSink raised;
    paint_scene(*scene.root, scene.styles, raised, PaintContext{});
    expect(raised.fills.size() == 1 && raised.texts.size() == 2, "a struck span draws one rule");
    if (raised.texts.size() == 2) {
        expect(raised.texts[1].rect.y < raised.texts[0].rect.y, "sup raises its run");
    }
}

void test_italic_and_wrap() {
    Scene scene = make_scene();
    // Wrap the paragraph in a 80 px content box: 10 bytes per line (word wrap at spaces).
    scene.text->set_bounds({10, 20, 80, 80});
    PaintData payload = *scene.text->paint_data();
    payload.wrap = PaintWrap::Wrap;
    payload.text = "one two three four";
    payload.spans_mut() = {PaintSpan{3, 0, 3}, PaintSpan{4, 4, 7}};
    scene.text->set_paint_data(std::move(payload));
    scene.styles.set(3,
                     styled({{"font-size", "16"}, {"font-style", "italic"}, {"color", "#ff0000"}}));
    scene.styles.set(4,
                     styled({{"font-size", "16"}, {"font-weight", "700"}, {"color", "#0000ff"}}));
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    std::size_t characters = 0;
    int lines = 0;
    float last_baseline = -1.0f;
    bool saw_bold_two = false;
    bool saw_italic_one = false;
    for (const RecordedText& run : sink.texts) {
        characters += run.text.size();
        if (run.baseline && *run.baseline != last_baseline) {
            last_baseline = *run.baseline;
            ++lines;
        }
        if (run.text == "two" && run.font_weight == 700 && run.color.b > 0.5f) {
            saw_bold_two = true;
        }
        if (run.text == "one" && run.italic && run.color.r > 0.5f) {
            saw_italic_one = true;
        }
    }
    expect(characters >= 15 && characters <= 18,
           "the 15 word characters are painted across the wrapped lines (painted " +
               std::to_string(characters) + ")");
    expect(lines >= 2, "the narrow box wraps the paragraph");
    expect(saw_bold_two, "the bold span keeps its weight on its line");
    expect(saw_italic_one, "the italic span carries the italic flag and colour");
}

void test_hit_test_routes_click_to_span() {
    Scene scene = make_scene(true);
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    // The painted run rects are parent-relative; the span must be hit-testable at the absolute
    // position of its run (parent at (10,20), link run at x = 10 + 31 * 8 = 258).
    expect(scene.second_span->bounds().width == 40.0f, "the span run rect is stored on the child");
    int span_clicks = 0;
    int text_clicks = 0;
    scene.second_span->bind_event(
        EventType::Click,
        [](void* context, const tessera::ui::Event&) { ++*static_cast<int*>(context); },
        &span_clicks);
    scene.text->bind_event(
        EventType::Click,
        [](void* context, const tessera::ui::Event&) { ++*static_cast<int*>(context); },
        &text_clicks);
    InputRouter router;
    InputEvent down;
    down.type = InputEventType::PointerDown;
    down.x = 270.0f;
    down.y = 28.0f;
    const auto pressed = router.dispatch(*scene.root, down);
    expect(pressed.target == scene.second_span, "pointer down resolves the span under the point");
    InputEvent up = down;
    up.type = InputEventType::PointerUp;
    const auto released = router.dispatch(*scene.root, up);
    expect(released.dispatched, "pointer up dispatches the synthesized click");
    expect(span_clicks == 1, "the span onClick runs");
    expect(text_clicks == 1, "the click bubbles to the parent Text");
    // A point on the plain run stays a parent hit.
    InputEvent plain = down;
    plain.type = InputEventType::PointerDown;
    plain.x = 20.0f;
    const auto plain_pressed = router.dispatch(*scene.root, plain);
    expect(plain_pressed.target == scene.text, "a plain run resolves to the parent Text");
}

// V-47: a link span with the Tab stop lowering gives it is reached by Tab, draws its
// `:focus-visible` outline around its run and follows its href on Enter.
void test_span_link_is_a_tab_stop() {
    Scene scene = make_scene(true);
    scene.second_span->set_aria("aria-href", "/terms");
    scene.second_span->set_focusable(true);
    scene.second_span->set_tab_index(0);
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});

    InputRouter router;
    router.focus_manager().set_root(*scene.root);
    std::string followed;
    router.set_link_handler([&followed](Node&, std::string_view href) { followed = href; });
    InputEvent press;
    press.type = InputEventType::KeyDown;
    press.key = tessera::ui::key::kTab;
    router.dispatch(*scene.root, press);
    expect(router.focus_manager().focused() == scene.second_span, "Tab reaches the link span");
    press.key = tessera::ui::key::kEnter;
    router.dispatch(*scene.root, press);
    expect(followed == "/terms", "Enter follows the focused span link");

    scene.styles.set(4, styled({{"font-size", "16"},
                                {"color", "#000000"},
                                {"outline-style", "solid"},
                                {"outline-width", "2px"},
                                {"outline-color", "#ff0000"}}));
    RecordingSink ringed;
    paint_scene(*scene.root, scene.styles, ringed, PaintContext{});
    bool top_edge = false;
    for (const auto& [rect, color] : ringed.fills) {
        top_edge = top_edge || (rect.x == 10.0f + 31 * kAdvance - 2.0f &&
                                rect.width == 5 * kAdvance + 4.0f && rect.height == 2.0f);
    }
    expect(top_edge, "the outline surrounds the link's run");

    // Focus changes only the span node: the parent's cached paint must not be replayed over it.
    tessera::ui::paint::PaintCache cache;
    PaintContext cached;
    cached.paint_cache = &cache;
    const ComputedStyle focused_style = scene.styles.compute(*scene.second_span);
    scene.styles.set(4, styled({{"font-size", "16"}, {"color", "#000000"}}));
    RecordingSink plain;
    paint_scene(*scene.root, scene.styles, plain, cached);
    for (Node* node : {scene.root.get(), scene.text, scene.first_span, scene.second_span}) {
        node->clear_dirty(tessera::ui::Dirty::All);
        node->clear_subtree_dirty(tessera::ui::Dirty::All);
    }
    scene.styles.set(4, focused_style);
    scene.second_span->mark_dirty(tessera::ui::Dirty::Style);
    RecordingSink repainted;
    paint_scene(*scene.root, scene.styles, repainted, cached);
    expect(repainted.fills.size() == 4, "the cached paragraph repaints with the ring");
}

void test_transform_skips_span_bounds() {
    Scene scene = make_scene();
    tessera::rendering::rhi::Mat3 transform;
    transform.m[0] = 2.0f;
    scene.text->set_transform(transform);
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    expect(scene.second_span->bounds().width == 0.0f,
           "a transformed Text keeps parent-level hit testing in V1");
}

// Issue #1004: a span below the paragraph's size is measured and drawn at its own size.
void test_shrunk_span() {
    Scene scene = make_scene();
    scene.styles.set(4, styled({{"font-size", "8"}, {"color", "#000000"}}));
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    expect(sink.texts.size() == 2, "a shrunk span still paints one run");
    if (sink.texts.size() == 2) {
        expect(sink.texts[0].rect.width == 31 * kAdvance, "the plain run keeps its advance");
        expect(sink.texts[1].rect.width == 5 * 4.0f, "the shrunk run advances at half the size");
        expect(sink.texts[1].rect.x == 10.0f + 31 * kAdvance, "it starts at the boundary");
        expect(sink.texts[1].font_size == 8.0f, "and is drawn at the span size");
    }
    // A span asking for a larger size keeps the paragraph's (the line box does not grow).
    scene.styles.set(4, styled({{"font-size", "32"}, {"color", "#000000"}}));
    RecordingSink grown;
    paint_scene(*scene.root, scene.styles, grown, PaintContext{});
    expect(grown.texts.size() == 2 && grown.texts[1].rect.width == 5 * kAdvance &&
               grown.texts[1].font_size == 16.0f,
           "a larger span keeps the paragraph size");
}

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

// Issue #1031: a span with its own font-feature-settings draws its slice with them, and the rest of
// the paragraph keeps the paragraph's features.
void test_span_features_reach_the_draw() {
    Scene scene = make_scene();
    scene.styles.set(
        4,
        styled({{"font-size", "16"}, {"color", "#000000"}, {"font-feature-settings", "'zero' 1"}}));
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    expect(sink.texts.size() == 2, "a featured span still paints one run per span");
    if (sink.texts.size() == 2) {
        expect(tessera::ui::text::resolve_font_features(sink.texts[0].features).empty(),
               "the plain run keeps the paragraph's (empty) features");
        expect(feature_value(sink.texts[1].features, "zero") == 1,
               "the span slice carries slashed-zero");
        expect(sink.texts[1].rect.width == 5 * kAdvance,
               "the stub advance is unchanged, so the geometry stays the old golden");
    }
}

// Issue #1031: a named alternate resolves through the style provider's @font-feature-values table,
// end to end through the paint pass; without the table the name selects nothing.
void test_named_alternates_through_the_provider() {
    Scene scene = make_scene();
    tessera::ui::style::FontFeatureValuesTable table;
    table.insert("Inter", tessera::ui::style::FontFeatureValuesKind::Stylistic, "fancy", {2});
    scene.styles.set_feature_values(std::move(table));
    scene.styles.set(4, styled({{"font-size", "16"},
                                {"color", "#000000"},
                                {"font-family", "Inter"},
                                {"font-variant-alternates", "stylistic(fancy)"}}));
    RecordingSink sink;
    paint_scene(*scene.root, scene.styles, sink, PaintContext{});
    expect(sink.texts.size() == 2, "the aliased span paints");
    if (sink.texts.size() == 2) {
        expect(feature_value(sink.texts[1].features, "salt") == 2,
               "stylistic(fancy) resolved to salt 2 on the span");
        expect(tessera::ui::text::resolve_font_features(sink.texts[0].features).empty(),
               "the paragraph without the alias stays featureless");
    }

    scene.styles.set_feature_values(tessera::ui::style::FontFeatureValuesTable{});
    RecordingSink without;
    paint_scene(*scene.root, scene.styles, without, PaintContext{});
    expect(without.texts.size() == 2 &&
               feature_value(without.texts[1].features, "salt") == 0xFFFFFFFFU,
           "without a table the name selects nothing");
}

} // namespace

int main() {
    test_shrunk_span();
    test_span_features_reach_the_draw();
    test_named_alternates_through_the_provider();
    test_one_line_golden();
    test_mark_background();
    test_decoration_and_shift();
    test_italic_and_wrap();
    test_hit_test_routes_click_to_span();
    test_transform_skips_span_bounds();
    test_span_link_is_a_tab_stop();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
