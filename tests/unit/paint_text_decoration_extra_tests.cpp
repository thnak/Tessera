// SPDX-License-Identifier: MIT

// Paint text decoration, continued (split from paint_text_decoration_tests.cpp): the empty-field
// placeholder, computed text-align on editable text, and the single-line field's horizontal scroll
// (typed text stays inside the box instead of spilling past its border).

#include "paint_text_decoration_test_util.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/text/font_features.hpp"
#include "tessera/ui/text/text_layout.hpp"

namespace {

using namespace paint_decoration_test;
using tessera::ui::text::FontFeatures;
using tessera::ui::text::FontFeaturesId;
using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextLayout;

bool has_feature(FontFeaturesId id, const char (&tag)[5]) {
    const FontFeatures features = tessera::ui::text::resolve_font_features(id);
    const std::uint32_t wanted =
        tessera::ui::text::font_feature_tag(tag[0], tag[1], tag[2], tag[3]);
    for (std::size_t i = 0; i < features.count; ++i) {
        if (features.items[i].tag == wanted && features.items[i].value != 0) {
            return true;
        }
    }
    return false;
}

float feature_advance(std::string_view text, const TextStyle& style, const void*) {
    // 4 px per byte when `salt` resolved, 8 px otherwise, so the alias changes the hit geometry.
    return static_cast<float>(text.size()) * (has_feature(style.features, "salt") ? 4.0f : 8.0f);
}

// Deterministic metrics source whose advances depend on the resolved OpenType features; layout
// uses the same per-feature advance so line boxes and hit tests agree.
class FeatureMetrics final : public tessera::ui::paint::PaintTextMetricsSource {
public:
    [[nodiscard]] std::uint32_t id() const override {
        return 91;
    }
    [[nodiscard]] FontMetrics metrics(const TextStyle& style) const override {
        return StubFontMetricsProvider{}.metrics(style);
    }
    [[nodiscard]] float advance(std::string_view text, const TextStyle& style) const override {
        return feature_advance(text, style, nullptr);
    }
    [[nodiscard]] TextLayout layout(std::string_view text, const TextStyle& style,
                                    const TextConstraints& constraints) const override {
        return tessera::ui::text::layout_text_measured(text, style, metrics(style), constraints,
                                                       &feature_advance, nullptr);
    }
};

// Issue #1101: an empty field paints its placeholder faded (#606: Chrome's #757575 on white); a
// value or a composition replaces it.
bool test_placeholder() {
    StubStyles styles;
    styles.set(1, decoration_style());
    Node node(1);
    node.set_bounds({0, 0, 120, 20});
    PaintData data = text_payload("");
    data.decoration_mut() = decoration(0);
    data.decoration_mut()->placeholder = "Search";
    node.set_paint_data(data);
    RecordingSink empty;
    paint_scene(node, styles, empty);
    const Event* hint = empty.first(EventKind::Text);
    bool ok = expect(hint != nullptr && hint->text == "Search", "an empty field paints its hint");
    ok = expect(hint != nullptr && hint->color.a > 0.54f && hint->color.a < 0.55f,
                "the hint is painted at Chrome's placeholder weight") &&
         ok;
    ok = expect(empty.count(EventKind::Fill) == 1, "the caret still draws over the hint") && ok;

    data.text = "ab";
    node.set_paint_data(data);
    RecordingSink filled;
    paint_scene(node, styles, filled);
    const Event* value = filled.first(EventKind::Text);
    ok = expect(value != nullptr && value->text == "ab" && value->color.a > 0.99f,
                "a non-empty field paints its value, not the hint") &&
         ok;

    data.text.clear();
    data.decoration_mut()->composition_active = true;
    data.decoration_mut()->preedit_text = "x";
    node.set_paint_data(data);
    RecordingSink composing;
    paint_scene(node, styles, composing);
    bool hint_seen = false;
    for (const Event& event : composing.events) {
        hint_seen = hint_seen || event.text == "Search";
    }
    return expect(!hint_seen, "an active composition hides the hint") && ok;
}

// A single-line field wider than its box: with the scroll the runtime publishes, the glyph run
// starts left of the content box and the caret sits at the box's right edge, not past it. The
// stub advance is 8 px per code point, so 20 code points in a 100 px box with the caret at the
// end scroll by 160 - 100 = 60 px. A scroll of zero keeps the old start-anchored overflow.
bool test_single_line_scroll_window() {
    Node node(1);
    node.set_element_kind("TextInput");
    node.set_bounds({0, 0, 100, 24});
    StubStyles styles;
    styles.set(1, styled({{"font-size", "16px"}, {"color", "white"}, {"overflow-x", "hidden"}}));
    PaintData data = text_payload("abcdefghijklmnopqrst");
    data.decoration_mut() = decoration(20);
    data.decoration_mut()->scroll_x = 60.0f;
    node.set_paint_data(std::move(data));

    RecordingSink sink;
    paint_scene(node, styles, sink);
    bool ok = true;
    const Event* text = sink.first(EventKind::Text);
    ok = expect(text != nullptr && text->rect.x == -60.0f,
                "the scrolled run starts left of the content box") &&
         ok;
    ok = expect(text != nullptr && sink.clip_pushes == 1,
                "the field's own overflow clips the spilled glyphs") &&
         ok;
    const Event* caret = sink.events.empty() ? nullptr : &sink.events.back();
    ok = expect(caret != nullptr && caret->kind == EventKind::Fill && caret->rect.x == 100.0f,
                "the caret sits at the right edge of the window, inside the box") &&
         ok;

    // Home returns the window to the start: a stored scroll past the caret is pulled back.
    PaintData home_data = text_payload("abcdefghijklmnopqrst");
    home_data.decoration_mut() = decoration(0);
    home_data.decoration_mut()->scroll_x = 60.0f;
    node.set_paint_data(std::move(home_data));
    RecordingSink home;
    paint_scene(node, styles, home);
    const Event* home_text = home.first(EventKind::Text);
    ok = expect(home_text != nullptr && home_text->rect.x == 0.0f,
                "a caret at the start pulls the window back to the start") &&
         ok;

    // A line that fits never scrolls, whatever offset was stored.
    PaintData short_data = text_payload("abc");
    short_data.decoration_mut() = decoration(3);
    short_data.decoration_mut()->scroll_x = 40.0f;
    node.set_paint_data(std::move(short_data));
    RecordingSink short_sink;
    paint_scene(node, styles, short_sink);
    const Event* short_text = short_sink.first(EventKind::Text);
    ok = expect(short_text != nullptr && short_text->rect.x == 0.0f,
                "text that fits paints at the start") &&
         ok;

    // The geometry helpers read the same window: the caret box paint draws is the IME rect, and a
    // point at the left edge of the scrolled field lands on the first visible glyph (byte 7 at
    // 8 px each with a 60 px scroll), not on the text's first byte.
    PaintData end_data = text_payload("abcdefghijklmnopqrst");
    end_data.decoration_mut() = decoration(20);
    end_data.decoration_mut()->scroll_x = 60.0f;
    node.set_paint_data(std::move(end_data));
    const ComputedStyle field_style =
        styled({{"font-size", "16px"}, {"color", "white"}, {"overflow-x", "hidden"}});
    const auto caret_box = tessera::ui::paint::text_field_caret_box(
        node, field_style, node.bounds(), 20, nullptr, 1.0f);
    ok = expect(caret_box.has_value() && caret_box->x == 100.0f,
                "the caret box sits at the scrolled window's right edge") &&
         ok;
    const auto hit =
        tessera::ui::paint::text_field_hit(node, field_style, node.bounds(), 4.0f, 5.0f, nullptr);
    ok = expect(hit.has_value() && hit->byte_offset == 8,
                "a hit at the field's left edge lands on the first visible glyph") &&
         ok;
    return ok;
}

// Issue #1011: the field geometry resolves a named `font-variant-alternates` against the sheet's
// `@font-feature-values` table, so caret boxes and hits agree with the painted advance.
bool test_alias_table_reaches_field_geometry() {
    Node node(1);
    node.set_element_kind("TextInput");
    node.set_bounds({0, 0, 200, 24});
    PaintData data = text_payload("abcde");
    data.decoration_mut() = decoration(5);
    node.set_paint_data(std::move(data));
    const ComputedStyle field_style = styled({{"font-size", "16px"},
                                              {"color", "white"},
                                              {"font-family", "Fancy"},
                                              {"font-variant-alternates", "stylistic(fancy)"}});
    tessera::ui::style::FontFeatureValuesTable table;
    table.insert("Fancy", tessera::ui::style::FontFeatureValuesKind::Stylistic, "fancy", {2});
    FeatureMetrics metrics;
    bool ok = true;
    const auto plain_hit =
        tessera::ui::paint::text_field_hit(node, field_style, node.bounds(), 9.0f, 5.0f, &metrics);
    ok = expect(plain_hit && plain_hit->byte_offset == 1,
                "without the table the name selects nothing (8 px per byte)") &&
         ok;
    const auto resolved_hit = tessera::ui::paint::text_field_hit(node, field_style, node.bounds(),
                                                                 9.0f, 5.0f, &metrics, &table);
    ok = expect(resolved_hit && resolved_hit->byte_offset == 2,
                "with the table salt resolves and the hit advances at 4 px per byte") &&
         ok;
    const auto node_hit = tessera::ui::paint::text_node_hit(node, field_style, node.bounds(), 9.0f,
                                                            5.0f, &metrics, &table);
    ok = expect(node_hit && node_hit->byte_offset == 2, "text_node_hit resolves the same table") &&
         ok;
    const auto plain_caret = tessera::ui::paint::text_field_caret_box(
        node, field_style, node.bounds(), 2, &metrics, 1.0f);
    const auto resolved_caret = tessera::ui::paint::text_field_caret_box(
        node, field_style, node.bounds(), 2, &metrics, 1.0f, &table);
    ok = expect(plain_caret && plain_caret->x == 16.0f && resolved_caret &&
                    resolved_caret->x == 8.0f,
                "the caret box follows the table-resolved advance") &&
         ok;
    return ok;
}

bool test_computed_text_align() {
    Node node(1);
    node.set_bounds({10, 20, 200, 40});
    StubStyles styles;
    styles.set(1, styled({{"font-size", "16px"}, {"color", "white"}, {"text-align", "right"}}));
    PaintData data = text_payload("abcde");
    data.decoration_mut() = decoration(5);
    node.set_paint_data(std::move(data));
    RecordingSink sink;
    paint_scene(node, styles, sink);
    const Event* text = sink.first(EventKind::Text);
    // 5 code points x 8 px = 40 px; right alignment puts the run at 10 + (200 - 40).
    return expect(text != nullptr && text->rect.x == 170.0f,
                  "an editable text node honors computed text-align");
}

} // namespace

int main() {
    bool ok = true;
    ok = test_placeholder() && ok;
    ok = test_single_line_scroll_window() && ok;
    ok = test_alias_table_reaches_field_geometry() && ok;
    ok = test_computed_text_align() && ok;
    if (!ok) {
        tessera::testing::err() << "paint_text_decoration_extra: failed\n";
        return 1;
    }
    tessera::testing::out() << "paint_text_decoration_extra: ok\n";
    return 0;
}
