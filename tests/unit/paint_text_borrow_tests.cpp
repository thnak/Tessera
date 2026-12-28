// SPDX-License-Identifier: MIT
//
// Painting a Text node borrows the metrics source's line boxes instead of taking a copy of them: a
// copy is an allocation per node per repaint. The source here counts which of the two paint asks
// for, over the stub, so no font is needed.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace paint = tessera::ui::paint;
namespace text = tessera::ui::text;
using tessera::ui::Node;
using tessera::ui::PaintData;

class CountingSource final : public paint::PaintTextMetricsSource {
public:
    std::uint32_t id() const override {
        return 7;
    }
    text::FontMetrics metrics(const text::TextStyle& style) const override {
        return stub_.metrics(style);
    }
    float advance(std::string_view value, const text::TextStyle& style) const override {
        return stub_.advance(value, style);
    }
    text::TextLayout layout(std::string_view value, const text::TextStyle& style,
                            const text::TextConstraints& constraints) const override {
        ++copies;
        return stub_.layout(value, style, constraints);
    }
    const text::TextLayout& borrow_layout(std::string_view value, const text::TextStyle& style,
                                          const text::TextConstraints& constraints,
                                          text::TextLayout& /*scratch*/) const override {
        ++borrows;
        kept_ = stub_.layout(value, style, constraints);
        return kept_;
    }
    mutable int copies = 0;
    mutable int borrows = 0;

private:
    paint::StubPaintTextMetrics stub_;
    mutable text::TextLayout kept_;
};

class Runs final : public paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const paint::TextDraw& run) override {
        texts.emplace_back(run.text);
    }
    std::vector<std::string> texts;
};

class Styles final : public paint::StyleProvider {
public:
    explicit Styles(const char* white_space) {
        style_.set("font-size", "10px");
        style_.set("white-space", white_space);
    }
    tessera::ui::style::ComputedStyle compute(const Node&) override {
        return style_;
    }

private:
    tessera::ui::style::ComputedStyle style_;
};

// The runs painted for one Text node; `source` null paints with the stub's copies.
std::vector<std::string> paint_one(const char* white_space, float height, std::uint32_t max_lines,
                                   const CountingSource* source) {
    Node root(1);
    root.set_bounds({0, 0, 80, height});
    PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = "alpha beta gamma delta epsilon zeta eta theta";
    data.max_lines = max_lines;
    root.set_paint_data(std::move(data));
    Styles styles(white_space);
    Runs sink;
    paint::PaintContext context;
    context.text_metrics_source = source;
    paint::paint_scene(root, styles, sink, context);
    return sink.texts;
}

bool check(const char* white_space, float height, std::uint32_t max_lines) {
    CountingSource source;
    const auto painted = paint_one(white_space, height, max_lines, &source);
    const auto expected = paint_one(white_space, height, max_lines, nullptr);
    if (source.copies != 0 || source.borrows == 0 || painted.empty() ||
        painted.size() != expected.size()) {
        tessera::testing::err() << "FAIL: white-space " << white_space << " max_lines " << max_lines
                                << ": copies " << source.copies << " borrows " << source.borrows
                                << " runs " << painted.size() << "/" << expected.size() << "\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    bool ok = check("normal", 200.0f, 0);
    ok = check("normal", 200.0f, 2) && ok;
    ok = check("nowrap", 14.0f, 0) && ok;
    return ok ? 0 : 1;
}
