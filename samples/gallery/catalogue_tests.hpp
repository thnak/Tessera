// SPDX-License-Identifier: MIT
//
// Shared by the catalogue runtime tests: the test groups and the small readers they use over the
// wave C fixture (wavec_fixture.hpp).
#pragma once

#include "wavec_fixture.hpp"

#include <string>

namespace catalogue {

namespace ui = tessera::ui;
using wavec::aria;
using wavec::check;

// The text a node paints, or "<none>".
[[nodiscard]] inline std::string text_of(const ui::Node* node) {
    return node != nullptr && node->paint_data().has_value() ? node->paint_data()->text
                                                             : std::string("<none>");
}

// catalogue_overlay_tests.cpp
void test_menus();
void test_context_menu();
void test_hover_surfaces();
void test_panels();
void test_lightbox();
void test_tour();
void test_toasts();

// catalogue_form_tags_tests.cpp
void test_form_tag_select();
void test_form_tag_inputs();

// catalogue_color_picker_tests.cpp
void test_color_picker();

// catalogue_picker_tests.cpp
void test_range_calendar();
void test_picker_keys();
void test_banner_calendar();

} // namespace catalogue
