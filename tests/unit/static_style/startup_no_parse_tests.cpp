// SPDX-License-Identifier: MIT
//
// Issue #1942: an app whose sheets are all build-time tables parses no CSS. An `AppHost` starts
// with an empty prepared sheet, the corpus tables and a theme asset blob, renders its first frame
// and a restyled one, and the CSS tokenizer counter (parse_counters.hpp, -DTESSERA_PARSE_COUNTERS)
// does not move. The first host of this process also materializes the built-in user-agent sheet,
// so that is covered too. Without the counters the test still runs the startup but proves nothing
// about parsing; the dev and ci presets turn them on.

#include "corpus_tables.hpp"
#include "tessera/app/host.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace {

namespace style = tessera::ui::style;
namespace testing = tessera::testing;
namespace ui = tessera::ui;

class CountingSink final : public ui::paint::PaintSink {
public:
    std::size_t fills = 0;
    void fill_rect(const tessera::rendering::rhi::Rect& /*rect*/,
                   const tessera::rendering::rhi::Color& /*color*/) override {
        ++fills;
    }
    void fill_rounded_rect(const tessera::rendering::rhi::Rect& /*rect*/,
                           const tessera::rendering::rhi::Color& /*color*/,
                           float /*radius*/) override {
        ++fills;
    }
    void draw_text(const ui::paint::TextDraw& /*run*/) override {}
};

std::vector<std::uint8_t> theme_blob() {
    style::ThemeAsset asset = style::default_theme_asset();
    asset.themes.front().tokens.push_back({"--brand", "#204060"});
    return style::serialize_theme_asset(asset);
}

void test_static_startup_parses_no_css() {
    testing::note_case("static_startup_parses_no_css");
    const std::vector<std::uint8_t> theme = theme_blob();
    const std::array sheets{style::StaticStylesheet{"corpus.css", corpus::kCorpusView}};

    ui::Node root{1};
    auto card_node = std::make_unique<ui::Node>(2);
    card_node->set_element_kind("View");
    card_node->set_class_name("card");
    ui::Node& card = root.add_child(std::move(card_node));
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};

    const std::uint64_t before = style::parse_count(style::ParseKind::Css);
    tessera::app::AppHost host(root, style::PreparedStyleSheet{}, loop, tessera::app::HostConfig{});
    host.register_static_stylesheets(sheets);
    host.register_embedded_theme(theme);
    CountingSink sink;
    (void)host.begin_frame(0.0);
    (void)host.paint(sink);
    host.end_frame();

    testing::expect(host.rejected_stylesheet_count() == 0 && host.rejected_theme_count() == 0,
                    "the tables and the theme blob were installed");
    testing::expect(host.theme_token("--brand").has_value(), "the theme asset is the active one");
    testing::expect(sink.fills > 0, "the first frame painted");
    // The corpus's range query for the default 800px window: 250px plus the 8px side paddings.
    testing::expect(card.bounds().width == 266.0f, "the card was styled from the tables");
    testing::expect(style::parse_count(style::ParseKind::Css) == before,
                    "startup and the first frame tokenized no CSS");

    card.set_class_name("card primary");
    (void)host.begin_frame(1.0 / 60.0);
    (void)host.paint(sink);
    host.end_frame();
    testing::expect(style::parse_count(style::ParseKind::Css) == before,
                    "a restyled frame tokenized no CSS");
}

// The counter is live, so the zero above means something.
void test_the_counter_sees_a_parse() {
    testing::note_case("the_counter_sees_a_parse");
    const std::uint64_t before = style::parse_count(style::ParseKind::Css);
    (void)style::prepare_stylesheet(".a { width: 1px; }");
    const std::uint64_t counted = style::parse_count(style::ParseKind::Css) - before;
    testing::expect(style::kParseCountersEnabled ? counted > 0 : counted == 0,
                    "a text parse is counted when the counters are compiled in");
}

} // namespace

int main() {
    test_static_startup_parses_no_css();
    test_the_counter_sees_a_parse();
    if (testing::failures() != 0) {
        tessera::testing::err() << "startup_no_parse: " << testing::failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "startup_no_parse: ok\n";
    return 0;
}
