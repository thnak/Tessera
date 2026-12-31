// SPDX-License-Identifier: MIT
//
// The AlertDialog and CommandPalette widths (issue #1910): a share of the window, never under a
// readable minimum, and never over 90% of the window.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#if !defined(TESSERA_ALERTDIALOG_CSS) || !defined(TESSERA_COMMANDPALETTE_CSS) ||                   \
    !defined(TESSERA_INSTRUMENT_THEME)
#error "the build must define the stylesheet and theme paths"
#endif

namespace {

namespace ui = tessera::ui;

int failures = 0;

std::string read(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

float width_at(const char* css, const char* box_class, float window) {
    ui::Node root(1);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    ui::Node& box = root.add_child(std::make_unique<ui::Node>(2));
    box.set_element_kind("View");
    box.set_class_name(box_class);
    tessera::app::HostConfig config;
    config.width = window;
    config.height = 600.0f;
    tessera::app::AppHost host(root, ui::style::prepare_stylesheet(read(css)), loop, config);
    const auto asset = ui::style::parse_theme_asset(read(TESSERA_INSTRUMENT_THEME));
    if (!asset) {
        return -1.0f;
    }
    host.register_embedded_theme(ui::style::serialize_theme_asset(*asset));
    if (!host.set_theme("instrument-light")) {
        return -1.0f;
    }
    (void)host.begin_frame(1.0 / 60.0);
    host.end_frame();
    return box.world_bounds().width;
}

void expect(const char* css, const char* box_class, float window, float width) {
    const float got = width_at(css, box_class, window);
    if (std::fabs(got - width) > 0.5f) {
        tessera::testing::err() << "library_dialog_width: " << box_class << " in a " << window
                                << "px window is " << got << ", expected " << width << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    // AlertDialog: 40vw, at least 360px, at most 90vw.
    expect(TESSERA_ALERTDIALOG_CSS, "tald", 1920.0f, 768.0f);
    expect(TESSERA_ALERTDIALOG_CSS, "tald", 475.0f, 360.0f);
    expect(TESSERA_ALERTDIALOG_CSS, "tald", 320.0f, 288.0f);
    // CommandPalette: 55vw, at least 480px, at most 90vw.
    expect(TESSERA_COMMANDPALETTE_CSS, "tcmd", 1920.0f, 1056.0f);
    expect(TESSERA_COMMANDPALETTE_CSS, "tcmd", 800.0f, 480.0f);
    expect(TESSERA_COMMANDPALETTE_CSS, "tcmd", 320.0f, 288.0f);
    return failures == 0 ? 0 : 1;
}
