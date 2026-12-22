// SPDX-License-Identifier: MIT
//
// `SidebarItem` layout end to end (docs/specs/components/Sidebar.md FR3 to FR7): the classes
// `packages/tessera-ui/SidebarItem.tsx` emits run with `sidebar.css` and the Instrument theme in
// the app host. An item without the optional props keeps its box, a level indents by one step, the
// count sits at the trailing edge, and the collapsed rail hides labels and counts, drops the indent
// and keeps the label of an item that has no icon.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#ifndef TESSERA_SIDEBAR_CSS
#error "TESSERA_SIDEBAR_CSS must be defined by the build"
#endif
#ifndef TESSERA_INSTRUMENT_THEME
#error "TESSERA_INSTRUMENT_THEME must be defined by the build"
#endif

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "library_sidebar_layout: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::fabs(a - b) < 0.5f;
}

std::string read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

struct Item {
    ui::Node* box = nullptr;
    ui::Node* icon = nullptr;
    ui::Node* label = nullptr;
    ui::Node* count = nullptr;
};

struct Fixture {
    explicit Fixture(const char* variant)
        : root(1),
          loop(clock) {
        bar = &add(root, "View", std::string("tsb ") + variant);
        plain = item("tsbi-level-0 tsbi-with-icon", true);
        for (std::size_t level = 0; level < levels.size(); ++level) {
            levels[level] = item("tsbi-level-" + std::to_string(level) + " tsbi-bare", false);
        }
        nested_icon = item("tsbi-level-2 tsbi-with-icon", true);

        tessera::app::HostConfig config;
        config.width = 600.0f;
        config.height = 400.0f;
        host = std::make_unique<tessera::app::AppHost>(
            root, ui::style::prepare_stylesheet(read(TESSERA_SIDEBAR_CSS) + kFixtureCss), loop,
            config);
        const auto asset = ui::style::parse_theme_asset(read(TESSERA_INSTRUMENT_THEME));
        check(asset.has_value(), "the Instrument theme parses");
        if (asset) {
            host->register_embedded_theme(ui::style::serialize_theme_asset(*asset));
            check(host->set_theme("instrument-light"), "the light theme applies");
        }
        (void)host->begin_frame(1.0 / 60.0);
        host->end_frame();
    }

    // The icon box and the text boxes have fixed sizes: the fixture has no font.
    static constexpr const char* kFixtureCss =
        "\n.fixture-icon { width: 20px; height: 20px; flex-shrink: 0; }"
        "\n.fixture-count { width: 16px; height: 16px; }"
        "\n.fixture-label { height: 16px; }";

    ui::Node& add(ui::Node& parent, const char* kind, const std::string& classes) {
        ui::Node& node = parent.add_child(std::make_unique<ui::Node>(++last_id));
        node.set_element_kind(kind);
        node.set_class_name(classes);
        return node;
    }

    Item item(const std::string& classes, bool with_icon) {
        Item out;
        out.box = &add(*bar, "View", "tsbi " + classes + " tsbi-off tsbi-enabled");
        if (with_icon) {
            out.icon = &add(*out.box, "View", "fixture-icon");
        }
        out.label = &add(*out.box, "Text", "tsbi-label fixture-label");
        out.count = &add(*out.box, "Text", "tsbi-count fixture-count");
        return out;
    }

    ui::NodeId last_id = 1;
    tessera::runtime::ManualClock clock;
    ui::Node root;
    tessera::runtime::RuntimeLoop loop;
    ui::Node* bar = nullptr;
    Item plain;
    std::array<Item, 4> levels;
    Item nested_icon;
    std::unique_ptr<tessera::app::AppHost> host;
};

float right(const ui::Node& node) {
    const auto bounds = node.world_bounds();
    return bounds.x + bounds.width;
}

void test_expanded() {
    const Fixture f("tsb-expanded");
    const auto box = f.plain.box->world_bounds();
    check(near(box.height, 32.0f), "an item is one control height");
    check(near(f.plain.icon->world_bounds().x, box.x + 8.0f) &&
              near(f.plain.label->world_bounds().x, box.x + 40.0f),
          "the icon starts at the item's padding and the label one gap after it");
    // The start of the content at each level, without an icon.
    constexpr std::array<float, 4> kIndent{8.0f, 20.0f, 32.0f, 48.0f};
    for (std::size_t level = 0; level < f.levels.size(); ++level) {
        const Item& item = f.levels[level];
        const float indent = kIndent[level];
        check(near(item.label->world_bounds().x - item.box->world_bounds().x, indent),
              "level " + std::to_string(level) + " indents its label by " + std::to_string(indent) +
                  ", got " +
                  std::to_string(item.label->world_bounds().x - item.box->world_bounds().x));
        check(near(item.box->world_bounds().width, box.width),
              "a nested item keeps the full row width");
        check(near(right(*item.count), right(*item.box) - 8.0f),
              "the count sits at the trailing edge");
    }
    check(near(f.nested_icon.icon->world_bounds().x, box.x + 32.0f),
          "a level indents the icon with the label");
}

void test_collapsed() {
    const Fixture f("tsb-collapsed");
    const auto box = f.plain.box->world_bounds();
    check(near(box.width, 32.0f) && near(box.height, 32.0f), "a rail item is a square");
    check(f.plain.label->world_bounds().width < 0.5f && f.plain.count->world_bounds().width < 0.5f,
          "the rail hides the label and the count");
    check(near(f.plain.icon->world_bounds().x, box.x + 6.0f) &&
              near(f.nested_icon.icon->world_bounds().x, box.x + 6.0f),
          "the rail centers every icon, the nested ones too");
    const Item& bare = f.levels[2];
    check(near(bare.label->world_bounds().x, bare.box->world_bounds().x) &&
              near(bare.label->world_bounds().width, 32.0f) &&
              bare.count->world_bounds().width < 0.5f,
          "an item without an icon keeps its label, as wide as the rail item");
}

} // namespace

int main() {
    test_expanded();
    test_collapsed();
    return failures == 0 ? 0 : 1;
}
