// SPDX-License-Identifier: MIT
//
// The build-time names of a generated component, end to end (ADR-120 slice 1): `Panel.g.hpp` is
// generated at build time from tests/fixtures/static_style/Panel.tsx by the real CLI. The test
// runs it under `TestApp` with a stylesheet and checks what the TSX promised: the literal class
// list and id are constants the component's tables installed, the stylesheet selectors match them,
// and the closed dynamic class flips between two constant handles without growing either name
// table.

#include "Panel.hpp"
#include "tessera/foundation/value/class_list.hpp"
#include "tessera/foundation/value/static_names.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace {

namespace style = tessera::ui::style;
namespace testing = tessera::testing;
namespace ui = tessera::ui;

constexpr std::uint64_t kHero = 2001;
constexpr std::uint64_t kInner = 2002;
constexpr std::uint64_t kToggle = 2003;

class PanelApp final : public testing::TestApp {
public:
    explicit PanelApp(Config config)
        : TestApp(std::move(config)) {}

    void build_scene() override {
        mount(panel_);
    }

    [[nodiscard]] const spanel::Panel& panel() const {
        return panel_;
    }

private:
    spanel::Panel panel_;
};

testing::TestApp::Config config() {
    testing::TestApp::Config result;
    result.stylesheet = ".panel.primary { width: 200px; height: 100px; }\n"
                        "#hero { min-height: 100px; }\n"
                        ".inner { width: 10px; height: 10px; }\n"
                        ".inner.on { width: 50px; }\n";
    return result;
}

void test_constants_are_installed_and_match_the_sheet() {
    testing::note_case("constants_are_installed_and_match_the_sheet");
    testing::expect(style::static_class_list_count() >= 3,
                    "the component installed its class lists (panel primary, inner, inner on)");
    testing::expect(style::static_symbol_count() >= 4, "and the names they are made of");

    PanelApp app(config());
    app.build();
    app.settle_frame();
    const ui::Node* hero = app.find(kHero);
    testing::expect(hero != nullptr, "the hero node exists");
    if (hero == nullptr) {
        return;
    }
    testing::expect(style::is_static(hero->class_list()), "a literal class is a build-time handle");
    testing::expect(hero->class_name() == "panel primary", "and reads back as written");
    testing::expect(hero->element_id() == "hero", "the literal id reads back");
    testing::expect(style::is_static(hero->element_id_symbol()), "and is a build-time symbol");
    testing::expect(hero->bounds().width == 200.0f && hero->bounds().height == 100.0f,
                    "the sheet's `.panel.primary` and `#hero` rules matched the constants");
}

void test_literal_queries_became_refs() {
    testing::note_case("literal_queries_became_refs");
    PanelApp app(config());
    app.build();
    app.settle_frame();
    testing::expect(app.panel().ref_hero() == app.find(kHero),
                    "`document.getElementById(\"hero\")` resolved to the hero node");
    testing::expect(app.panel().ref_toggle() == app.find(kToggle),
                    "`document.querySelector(\"view > button\")` resolved to the button");
}

void test_closed_dynamic_class_flips_between_constants() {
    testing::note_case("closed_dynamic_class_flips_between_constants");
    PanelApp app(config());
    app.build();
    app.settle_frame();
    const ui::Node* inner = app.find(kInner);
    testing::expect(inner != nullptr, "the inner node exists");
    if (inner == nullptr) {
        return;
    }
    testing::expect(inner->class_name() == "inner" && inner->bounds().width == 10.0f,
                    "off: the base class, the base width");
    testing::expect(style::is_static(inner->class_list()), "the off value is a constant handle");
    const std::size_t symbols_before = style::symbols().size();
    const std::size_t lists_before = style::class_lists().size();

    testing::expect(app.tap(kToggle), "the button is tapped");
    app.settle_frame();
    testing::expect(inner->class_name() == "inner on" && inner->bounds().width == 50.0f,
                    "on: the second class, the cascade picked `.inner.on`");
    testing::expect(style::is_static(inner->class_list()), "the on value is a constant handle");
    testing::expect(app.tap(kToggle), "tapped again");
    app.settle_frame();
    testing::expect(inner->class_name() == "inner" && inner->bounds().width == 10.0f, "and back");
    testing::expect(style::symbols().size() == symbols_before &&
                        style::class_lists().size() == lists_before,
                    "flipping the class interned nothing");
}

} // namespace

int main() {
    test_literal_queries_became_refs();
    test_constants_are_installed_and_match_the_sheet();
    test_closed_dynamic_class_flips_between_constants();
    if (testing::failures() != 0) {
        tessera::testing::err() << "static_style_panel: " << testing::failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "static_style_panel: ok\n";
    return 0;
}
