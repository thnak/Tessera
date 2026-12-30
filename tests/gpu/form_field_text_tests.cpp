// SPDX-License-Identifier: MIT
//
// The pixels of a form-bound TextInput: the generated `FormPage` rendered offscreen, then the
// inside of each widget's box checked for glyph ink. A bound field carries no `value` prop, so only
// the form binding can put text there. Skips without a Vulkan device.

#include "FormPage.hpp"
#include "tessera/harness/frame_capture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstddef>
#include <string_view>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

namespace ui = tessera::ui;

// The widgets alone are white boxes with black text; everything else is left unstyled.
constexpr std::string_view kSheet =
    "TextInput { width: 200px; height: 28px; font-size: 18px; color: #000000; "
    "background-color: #ffffff; }";

ui::Node* find_input(ui::Node& node, int& skip) {
    if (node.element_kind() == "TextInput" && skip-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_input(*child, skip)) {
            return found;
        }
    }
    return nullptr;
}

// Dark pixels inside the node's box, inside its border.
std::size_t ink(const tessera::harness::RgbaImage& image, const ui::Node& node) {
    auto box = node.bounds();
    constexpr float kBorder = 4.0F;
    box = {box.x + kBorder, box.y + kBorder, box.width - 2 * kBorder, box.height - 2 * kBorder};
    std::size_t count = 0;
    for (auto y = static_cast<std::size_t>(std::ceil(box.y));
         y < static_cast<std::size_t>(box.y + box.height) && y < image.height; ++y) {
        for (auto x = static_cast<std::size_t>(std::ceil(box.x));
             x < static_cast<std::size_t>(box.x + box.width) && x < image.width; ++x) {
            if (image.rgba[(y * image.width + x) * 4] < 128) {
                ++count;
            }
        }
    }
    return count;
}

} // namespace

int main() {
    demo::FormPage page;
    ui::Node root(1);
    page.build(root);
    page.mount();
    int first = 0;
    int second = 1;
    const ui::Node* email = find_input(root, first);
    const ui::Node* age = find_input(root, second);
    if (email == nullptr || age == nullptr) {
        tessera::testing::err() << "form_field_text: the widgets were not built\n";
        return 1;
    }
    tessera::app::CaptureOptions options;
    options.width = 400;
    options.height = 600;
    options.font_path = TESSERA_TEST_FONT;
    const auto frame = tessera::harness::capture_scene_frame(
        tessera::harness::CompareMode::GpuSmoke, root, kSheet, options);
    if (!frame) {
        if (frame.error().unavailable()) {
            tessera::testing::out()
                << "form_field_text: skipped (" << frame.error().message << ")\n";
            return 0;
        }
        tessera::testing::err() << "form_field_text: " << frame.error().message << "\n";
        return 1;
    }
    // `age` is seeded with "0". `email` is empty and shows only its faded placeholder.
    const std::size_t age_ink = ink(*frame, *age);
    tessera::testing::out() << "form_field_text: age " << age_ink << ", email "
                            << ink(*frame, *email) << "\n";
    if (age_ink < 10) {
        tessera::testing::err() << "form_field_text: the seeded value is not painted\n";
        return 1;
    }
    page.unmount();
    return 0;
}
