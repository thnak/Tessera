// SPDX-License-Identifier: MIT
//
// Horizontal line alignment in paint (`text-align` and, since issue #1310, `text-align-last`).
// Split from `paint_text_wrap_tests.cpp` when that file reached the 500-line hard limit: the
// subject here is where a line's origin sits, not how the lines were broken.
//
// The rule under test: `text-align` sets every line, `text-align-last` overrides the last one only,
// and `auto` (the initial value) leaves the last line with the paragraph alignment. Alignment never
// changes line breaking, so every alignment paints the same number of lines.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <initializer_list>
#include <map>
#include <optional>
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
using tessera::ui::PaintTextAlign;
using tessera::ui::PaintWrap;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::ComputedStyle;

constexpr std::string_view kParagraph = "one two three four five six seven eight nine ten";

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_text_align: " << message << "\n";
    }
    return condition;
}

struct RecordedText {
    Rect rect;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {}
    void fill_rounded_rect(const Rect&, const Color&, float) override {}
    void push_clip(const RoundedClip&) override {}
    void pop_clip() override {}
    void draw_text(const TextDraw& run) override {
        texts.push_back(RecordedText{run.rect});
    }

    std::vector<RecordedText> texts;
};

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

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> pairs) {
    ComputedStyle style;
    for (const auto& [name, value] : pairs) {
        style.set(name, value);
    }
    return style;
}

PaintData paragraph() {
    PaintData data;
    data.text = std::string(kParagraph);
    data.wrap = PaintWrap::Wrap;
    return data;
}

// Paints one wrapped paragraph with the given `text-align` and `text-align-last`.
std::vector<RecordedText> paint_aligned(const char* align, const char* align_last) {
    Node node(1);
    node.set_bounds({0, 0, 120, 200});
    node.set_paint_data(paragraph());
    StubStyles styles;
    styles.set(
        1, styled({{"font-size", "16px"}, {"text-align", align}, {"text-align-last", align_last}}));
    RecordingSink sink;
    paint_scene(node, styles, sink);
    return sink.texts;
}

// `text-align-last` moves the last line only; every earlier line keeps `text-align`, and the number
// of lines never changes.
bool test_text_align_last() {
    const auto start = paint_aligned("start", "auto");
    const auto last_end = paint_aligned("start", "end");
    const auto last_center = paint_aligned("start", "center");
    if (!expect(start.size() >= 2 && last_end.size() == start.size() &&
                    last_center.size() == start.size(),
                "every alignment paints the same number of lines")) {
        return false;
    }
    bool ok = true;
    for (std::size_t i = 0; i + 1 < start.size(); ++i) {
        ok = ok && expect(last_end[i].rect.x == start[i].rect.x,
                          "text-align-last leaves the earlier lines alone");
    }
    const std::size_t last = start.size() - 1;
    return ok &&
           expect(last_end[last].rect.x > start[last].rect.x,
                  "text-align-last:end shifts the last line right") &&
           expect(last_center[last].rect.x > start[last].rect.x,
                  "text-align-last:center shifts the last line right") &&
           expect(last_end[last].rect.x > last_center[last].rect.x,
                  "end shifts the last line further than center");
}

// `text-align` alone still moves every line, including the last, when `text-align-last` is `auto`.
bool test_text_align_whole_paragraph() {
    const auto start = paint_aligned("start", "auto");
    const auto center = paint_aligned("center", "auto");
    const auto end = paint_aligned("end", "auto");
    if (!expect(start.size() == center.size() && start.size() == end.size(),
                "the three alignments paint the same lines")) {
        return false;
    }
    bool ok = true;
    for (std::size_t i = 0; i < start.size(); ++i) {
        ok = ok && expect(center[i].rect.x >= start[i].rect.x && end[i].rect.x >= center[i].rect.x,
                          "every line moves right from start to center to end");
    }
    return ok;
}

// An explicit `Wrap` box snapped a fraction narrower than its line still paints one line: a
// Markdown table cell broke "done" into "don"/"e" this way.
bool test_exact_fit_explicit_wrap() {
    PaintData data = paragraph();
    data.text = "done";
    tessera::ui::paint::StubPaintTextMetrics metrics;
    tessera::ui::text::TextStyle text_style;
    text_style.font_size = 16.0f;
    const float natural = metrics.layout(data.text, text_style, {}).lines.front().width;
    Node node(1);
    node.set_bounds({0, 0, natural - 0.5f, 20});
    node.set_paint_data(std::move(data));
    StubStyles styles;
    styles.set(1, styled({{"font-size", "16px"}}));
    RecordingSink sink;
    paint_scene(node, styles, sink);
    return expect(sink.texts.size() == 1, "a line short by half a pixel is not wrapped");
}

} // namespace

int main() {
    bool ok = test_text_align_last();
    ok = test_text_align_whole_paragraph() && ok;
    ok = test_exact_fit_explicit_wrap() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "paint_text_align: ok\n";
    return 0;
}
