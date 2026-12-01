// SPDX-License-Identifier: MIT

#include "test_app_sheet.hpp"

namespace tessera::testing {

ui::style::CompiledStyleSheet compile_for_window(const TestApp::Config& config) {
    ui::style::MediaContext media;
    media.viewport_width = static_cast<double>(config.width);
    media.viewport_height = static_cast<double>(config.height);
    media.resolution_dpi = 96.0 * static_cast<double>(config.dpi_scale);
    return ui::style::compile_stylesheet(config.stylesheet, ui::style::Origin::Author, {}, media);
}

} // namespace tessera::testing
