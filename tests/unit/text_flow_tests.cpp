// SPDX-License-Identifier: MIT
//
// The line-breaking properties (docs/design/text-line-flow.md): overflow-wrap, word-break,
// text-indent, text-wrap and line-clamp. Computed-value mapping, the wrap itself on the
// deterministic stub advance (font-size / 2 per code point), the validator and `@supports`, and the
// painted ellipsis of a clamped last line.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintWrap;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::evaluate_supports;
using tessera::ui::style::parse_supports_condition;
using tessera::ui::style::PropertyRegistry;
using tessera::ui::style::StyleDiagnosticKind;
using tessera::ui::text::FontMetrics;
using tessera::ui::text::layout_text;
using tessera::ui::text::OverflowWrap;
using tessera::ui::text::text_style_from;
using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextLayout;
using tessera::ui::text::TextStyle;
using tessera::ui::text::WhiteSpace;
using tessera::ui::text::WordBreak;

const FontMetrics kMetrics{12.8f, 3.2f, 3.2f};
constexpr float kLineHeight = 19.2f;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "text_flow: " << message << "\n";
    }
    return condition;
}

TextStyle base_style() {
    TextStyle style;
    style.font_size = 10.0f; // 5 px per code point
    return style;
}

TextLayout wrap(std::string_view text, const TextStyle& style, float width) {
    TextConstraints constraints;
    constraints.max_width = width;
    return layout_text(text, style, kMetrics, constraints);
}

TextStyle computed_style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle computed;
    computed.set("font-size", "10px");
    for (const auto& [property, value] : values) {
        computed.set(property, value);
    }
    return text_style_from(computed);
}

bool computed_values() {
    const TextStyle initial = text_style_from(ComputedStyle{});
    bool ok = expect(initial.overflow_wrap == OverflowWrap::Break &&
                         initial.word_break == WordBreak::Normal && !initial.text_wrap_balance &&
                         initial.max_lines == 0 && initial.text_indent == 0.0f,
                     "an empty style keeps today's wrapping");
    ok =
        expect(computed_style({{"overflow-wrap", "normal"}}).overflow_wrap == OverflowWrap::Normal,
               "overflow-wrap: normal") &&
        expect(computed_style({{"overflow-wrap", "anywhere"}}).overflow_wrap ==
                   OverflowWrap::Anywhere,
               "overflow-wrap: anywhere") &&
        expect(computed_style({{"word-break", "break-all"}}).word_break == WordBreak::BreakAll,
               "word-break: break-all") &&
        expect(computed_style({{"overflow-wrap", "normal"}, {"word-break", "break-word"}})
                       .overflow_wrap == OverflowWrap::Anywhere,
               "word-break: break-word is overflow-wrap: anywhere") &&
        expect(computed_style({{"text-wrap", "balance"}}).text_wrap_balance,
               "text-wrap: balance") &&
        expect(computed_style({{"text-wrap", "nowrap"}}).white_space == WhiteSpace::NoWrap,
               "text-wrap: nowrap folds normal into nowrap") &&
        expect(computed_style({{"text-wrap", "nowrap"}, {"white-space", "pre-wrap"}}).white_space ==
                   WhiteSpace::Pre,
               "text-wrap: nowrap folds pre-wrap into pre") &&
        expect(computed_style({{"text-wrap", "pretty"}}).white_space == WhiteSpace::Normal,
               "pretty is wrap") &&
        expect(computed_style({{"white-space-collapse", "preserve"}}).white_space_collapse ==
                   tessera::ui::text::WhiteSpaceCollapse::Preserve,
               "white-space-collapse: preserve") &&
        expect(computed_style({{"white-space-collapse", "collapse"}}).white_space_collapse ==
                   tessera::ui::text::WhiteSpaceCollapse::Collapse,
               "white-space-collapse: collapse") &&
        expect(computed_style({{"white-space-collapse", "breaks"}}).white_space_collapse ==
                   tessera::ui::text::WhiteSpaceCollapse::Collapse,
               "white-space-collapse: breaks computes as collapse (no breaks mode in V1)") &&
        expect(computed_style({{"text-indent", "2em"}}).text_indent == 20.0f, "text-indent: 2em") &&
        expect(computed_style({{"text-indent", "-4px"}}).text_indent == -4.0f,
               "a negative indent hangs") &&
        expect(computed_style({{"text-indent", "10%"}}).text_indent == 0.0f,
               "a percentage indent computes to 0") &&
        expect(computed_style({{"line-clamp", "3"}}).max_lines == 3, "line-clamp: 3") &&
        expect(computed_style({{"line-clamp", "none"}}).max_lines == 0, "line-clamp: none") && ok;
    return ok;
}

bool overflow_wrap_rules() {
    TextStyle style = base_style();
    // Ten code points (50 px) in a 30 px line.
    const TextLayout split = wrap("abcdefghij", style, 30.0f);
    bool ok = expect(split.lines.size() == 2 && split.lines[0].end == 6,
                     "the default splits an over-long word at the last code point that fits");
    style.overflow_wrap = OverflowWrap::Normal;
    const TextLayout overflow = wrap("abcdefghij", style, 30.0f);
    ok = expect(overflow.lines.size() == 1 && overflow.lines[0].width == 50.0f,
                "overflow-wrap: normal lets the word overflow on one line") &&
         expect(overflow.width == 50.0f, "the layout is as wide as the overflowing word") && ok;
    // Words that fit still wrap at the space.
    const TextLayout words = wrap("aaaa bbbb cc", style, 50.0f);
    ok = expect(words.lines.size() == 2, "normal still wraps between words") && ok;
    // A short word after an over-long one starts a fresh line.
    const TextLayout after = wrap("abcdefghij kk", style, 30.0f);
    ok = expect(after.lines.size() == 2 && after.lines[1].begin == 11,
                "the word after an overflowing one wraps to the next line") &&
         ok;
    return ok;
}

// A box sized to its widest line can come back a few ulps narrow; the word stays whole (#1910).
bool fit_slack_rules() {
    const TextStyle style = base_style();
    const TextLayout layout = wrap("aaaa bbbb", style, 19.99999f);
    return expect(layout.lines.size() == 2 && layout.lines[0].end == 4 && layout.lines[1].end == 9,
                  "a width a rounding error short of a word does not split it");
}

bool word_break_rules() {
    TextStyle style = base_style();
    const TextLayout normal = wrap("aaa bbbbbbbb", style, 40.0f);
    bool ok =
        expect(normal.lines.size() == 2 && normal.lines[0].end == 3, "normal breaks at the space");
    style.word_break = WordBreak::BreakAll;
    const TextLayout all = wrap("aaa bbbbbbbb", style, 40.0f);
    ok = expect(all.lines.size() == 2 && all.lines[0].end == 8 && all.lines[1].end == 12,
                "break-all fills the line and breaks inside the word") &&
         ok;
    // A multi-byte code point is never cut.
    const TextLayout utf8 = wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", style, 10.0f);
    ok = expect(utf8.lines.size() == 2 && utf8.lines[0].end == 4,
                "break-all cuts between code points") &&
         ok;
    // Without a width constraint nothing breaks.
    const TextLayout open = wrap("aaa bbbbbbbb", style, 1.0e9f);
    ok = expect(open.lines.size() == 1, "break-all needs a line to break") && ok;
    return ok;
}

bool indent_rules() {
    TextStyle style = base_style();
    const TextLayout plain = wrap("aaaa bbbb", style, 50.0f);
    bool ok = expect(plain.lines.size() == 1, "45 px fit a 50 px line");
    style.text_indent = 20.0f;
    const TextLayout indented = wrap("aaaa bbbb", style, 50.0f);
    ok = expect(indented.lines.size() == 2 && indented.lines[0].indent == 20.0f &&
                    indented.lines[0].width == 40.0f && indented.lines[1].indent == 0.0f,
                "the indent narrows the first line only") &&
         ok;
    // A hard newline starts a paragraph without an indent.
    const TextLayout paragraphs = wrap("aa\nbb", style, 100.0f);
    ok = expect(paragraphs.lines.size() == 2 && paragraphs.lines[1].indent == 0.0f,
                "only the first line of the text is indented") &&
         ok;
    // The list-marker box and text-indent add.
    style.first_line_indent = 8.0f;
    const TextLayout both = wrap("aa", style, 100.0f);
    ok = expect(both.lines[0].indent == 28.0f, "marker box and text-indent add") && ok;
    style.first_line_indent = 0.0f;
    style.text_indent = -5.0f;
    const TextLayout hanging = wrap("aaaa", style, 100.0f);
    ok = expect(hanging.lines[0].indent == -5.0f && hanging.lines[0].width == 15.0f,
                "a negative indent pulls the first line out") &&
         ok;
    return ok;
}

bool balance_rules() {
    TextStyle style = base_style();
    const char* text = "aaaa bb cc dddddd";
    const TextLayout greedy = wrap(text, style, 50.0f);
    bool ok = expect(greedy.lines.size() == 2 && greedy.lines[0].end == 10,
                     "the greedy wrap fills the first line");
    style.text_wrap_balance = true;
    const TextLayout balanced = wrap(text, style, 50.0f);
    ok = expect(balanced.lines.size() == 2 && balanced.lines[0].end == 7,
                "balance moves a word to the second line") &&
         expect(balanced.lines[0].width <= 46.0f && balanced.lines[1].width <= 46.0f,
                "both lines are no wider than the narrowest split") &&
         expect(balanced.width == greedy.width, "the box keeps the greedy width") && ok;
    const TextLayout one = wrap("aaaa", style, 50.0f);
    ok = expect(one.lines.size() == 1, "one line stays one line") && ok;
    const TextLayout newline = wrap("aaaa bb cc dddddd\nx", style, 50.0f);
    ok = expect(newline.lines[0].end == 10, "a hard newline skips balancing") && ok;
    return ok;
}

bool clamp_rules() {
    TextStyle style = base_style();
    const char* text = "aaaa bbbb cccc dddd eeee";
    style.max_lines = 2;
    const TextLayout clamped = wrap(text, style, 50.0f);
    bool ok =
        expect(clamped.lines.size() == 2 && !clamped.lines[0].clamped && clamped.lines[1].clamped,
               "line-clamp keeps N lines and marks the last");
    ok = expect(clamped.height == 2.0f * kLineHeight, "the height is the kept lines") && ok;
    style.max_lines = 5;
    const TextLayout loose = wrap(text, style, 50.0f);
    ok = expect(loose.lines.size() == 3 && !loose.lines.back().clamped,
                "a text with fewer lines is not clamped") &&
         ok;
    style.max_lines = 3;
    ok = expect(wrap(text, style, 50.0f).lines.size() == 3 &&
                    !wrap(text, style, 50.0f).lines.back().clamped,
                "exactly N lines is not clamped") &&
         ok;
    return ok;
}

bool validation_rules() {
    PropertyRegistry registry;
    const auto accepted = [&](const char* property, const char* value) {
        const auto result = registry.expand(Declaration{property, value, false, 0});
        return !result.declarations.empty() && result.diagnostics.empty();
    };
    const auto rejected = [&](const char* property, const char* value) {
        const auto result = registry.expand(Declaration{property, value, false, 0});
        return result.declarations.empty() && !result.diagnostics.empty() &&
               result.diagnostics.front().kind == StyleDiagnosticKind::UnsupportedValue;
    };
    const auto supported = [&registry](const char* property, const char* value) {
        const auto parsed =
            parse_supports_condition(std::string("(") + property + ": " + value + ")");
        return parsed.ok && evaluate_supports(parsed.condition, registry);
    };
    bool ok = true;
    for (const auto& [property, value] :
         std::vector<std::pair<const char*, const char*>>{{"overflow-wrap", "anywhere"},
                                                          {"word-break", "break-all"},
                                                          {"hyphens", "auto"},
                                                          {"text-wrap", "balance"},
                                                          {"text-indent", "-1.5em"},
                                                          {"text-indent", "0"},
                                                          {"line-clamp", "3"},
                                                          {"line-clamp", "none"},
                                                          {"white-space-collapse", "preserve"},
                                                          {"white-space-collapse", "collapse"}}) {
        ok = expect(accepted(property, value), "a valid value is accepted") && ok;
        ok = expect(supported(property, value), "@supports agrees with the validator") && ok;
    }
    for (const auto& [property, value] :
         std::vector<std::pair<const char*, const char*>>{{"overflow-wrap", "wrap"},
                                                          {"word-break", "sideways"},
                                                          {"hyphens", "yes"},
                                                          {"text-wrap", "tight"},
                                                          {"text-indent", "10%"},
                                                          {"text-indent", "5"},
                                                          {"text-indent", "2em hanging"},
                                                          {"line-clamp", "0"},
                                                          {"line-clamp", "2.5"},
                                                          {"line-clamp", "-1"},
                                                          {"white-space-collapse", "sideways"}}) {
        ok = expect(rejected(property, value), "an invalid value is rejected") && ok;
        ok = expect(!supported(property, value), "@supports rejects it too") && ok;
    }
    return ok;
}

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void push_clip(const RoundedClip&) override {}
    void pop_clip() override {}
    void draw_text(const TextDraw& run) override {
        texts.emplace_back(run.text);
    }
    std::vector<std::string> texts;
};

class StubStyles final : public StyleProvider {
public:
    ComputedStyle compute(const Node&) override {
        return style;
    }
    ComputedStyle style;
};

bool clamp_paint() {
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 80.0f, 100.0f});
    PaintData data;
    data.text = "aaaa bbbb cccc dddd eeee";
    data.wrap = PaintWrap::Wrap;
    node.set_paint_data(data);
    StubStyles styles;
    styles.style.set("font-size", "16px");
    styles.style.set("line-clamp", "2");
    RecordingSink sink;
    paint_scene(node, styles, sink);
    std::size_t ellipses = 0;
    bool eeee = false;
    for (const std::string& run : sink.texts) {
        ellipses += run == "\xE2\x80\xA6" ? 1 : 0;
        eeee = eeee || run.find("eeee") != std::string::npos;
    }
    return expect(ellipses == 1 && !sink.texts.empty() && sink.texts.back() == "\xE2\x80\xA6",
                  "the clamped last line ends in one ellipsis") &&
           expect(!eeee, "the clamped lines are not painted");
}

} // namespace

int main() {
    bool ok = true;
    ok = computed_values() && ok;
    ok = overflow_wrap_rules() && ok;
    ok = fit_slack_rules() && ok;
    ok = word_break_rules() && ok;
    ok = indent_rules() && ok;
    ok = balance_rules() && ok;
    ok = clamp_rules() && ok;
    ok = validation_rules() && ok;
    ok = clamp_paint() && ok;
    if (!ok) {
        tessera::testing::err() << "text_flow: failed\n";
        return 1;
    }
    tessera::testing::out() << "text_flow: ok\n";
    return 0;
}
