// SPDX-License-Identifier: MIT

// The library Thumbnail's frame states (docs/specs/components/Thumbnail.md FR1 to FR5) headless
// through generated C++: the loading frame shows the skeleton layer and hides image and
// placeholder, the empty frame shows the placeholder, uploading draws the polite status with the
// clamped percent (150 -> 100%), and the remove button calls `onRemove`. No GPU, no clock.

#include "Host.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

ui::Node* find_by_class(ui::Node& node, std::string_view class_name) {
    if (node.class_name() == class_name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_by_class(*child, class_name)) {
            return found;
        }
    }
    return nullptr;
}

ui::Node* find_by_role(ui::Node& node, std::string_view role) {
    if (node.role() == role) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_by_role(*child, role)) {
            return found;
        }
    }
    return nullptr;
}

ui::Node* find_group(ui::Node& node, std::string_view label) {
    if (node.role() == "group" && aria(node, "aria-label") == label) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_group(*child, label)) {
            return found;
        }
    }
    return nullptr;
}

bool has_text(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (has_text(*child, text)) {
            return true;
        }
    }
    return false;
}

bool has_path(ui::Node& node) {
    return find_by_class(node, "ticon-path") != nullptr;
}

std::string display_of(const ui::Node* node) {
    if (node == nullptr) {
        return "<missing>";
    }
    for (const ui::InlineStyleDeclaration& declaration : node->inline_style()) {
        if (declaration.name() == "display") {
            return declaration.is_typed() ? ui::style::inline_value_text(declaration.typed())
                                          : std::string(declaration.value());
        }
    }
    return "<absent>";
}

} // namespace

int main() {
    ui::Node root(1);
    thumbnail_states::Host host;
    host.build(root);
    host.apply_props();

    ui::Node* idle = find_group(root, "idle");
    ui::Node* loading = find_group(root, "loading");
    ui::Node* empty = find_group(root, "empty");
    ui::Node* both = find_group(root, "both");
    ui::Node* uploading = find_group(root, "uploading");
    ui::Node* over = find_group(root, "over");
    ui::Node* removable = find_group(root, "removable");
    check(idle != nullptr && loading != nullptr && empty != nullptr && both != nullptr &&
              uploading != nullptr && over != nullptr && removable != nullptr,
          "all seven thumbnails exist");
    if (idle == nullptr || loading == nullptr || empty == nullptr || both == nullptr ||
        uploading == nullptr || over == nullptr || removable == nullptr) {
        return 1;
    }

    // Idle: the picture layer is shown, skeleton and placeholder hidden (FR1).
    check(display_of(find_by_class(*idle, "tth-image")) == "flex", "idle shows the picture layer");
    check(display_of(find_by_class(*idle, "tth-skeleton")) == "none",
          "idle hides the skeleton layer");
    check(display_of(find_by_class(*idle, "tth-placeholder")) == "none",
          "idle hides the placeholder layer");

    // Loading: skeleton shown, picture and placeholder hidden (FR2).
    check(display_of(find_by_class(*loading, "tth-skeleton")) == "flex",
          "loading shows the skeleton layer");
    check(display_of(find_by_class(*loading, "tth-image")) == "none",
          "loading hides the picture layer");
    check(display_of(find_by_class(*loading, "tth-placeholder")) == "none",
          "loading hides the placeholder layer");
    check(find_by_class(*loading, "tsk tsk-rect") != nullptr, "loading composes the Skeleton");

    // Empty (not loading): placeholder shown with its glyph (FR3).
    check(display_of(find_by_class(*empty, "tth-placeholder")) == "flex",
          "empty shows the placeholder layer");
    check(display_of(find_by_class(*empty, "tth-image")) == "none",
          "empty hides the picture layer");
    check(has_text(*empty, "blank"), "empty shows the placeholder text");
    ui::Node* text_frame = find_by_class(*empty, "tth-placeholder");
    ui::Node* icon_frame = find_by_class(*both, "tth-placeholder");
    check(text_frame != nullptr && find_by_role(*text_frame, "img") == nullptr,
          "a placeholder text replaces the icon");
    check(icon_frame != nullptr && !has_text(*icon_frame, "blank") && has_path(*icon_frame),
          "without a text the placeholder is an icon");

    // Both set: loading wins over empty (ORD1).
    check(display_of(find_by_class(*both, "tth-skeleton")) == "flex",
          "loading wins over empty: skeleton shown");
    check(display_of(find_by_class(*both, "tth-placeholder")) == "none",
          "loading wins over empty: placeholder hidden");

    // Uploading: the polite status names the percent, clamped to 100 (FR4, AR3).
    ui::Node* status = find_by_role(*uploading, "status");
    check(status != nullptr && aria(*status, "aria-label") == "Uploading 40%",
          "uploading shows the Uploading 40% status");
    check(has_text(*uploading, "40%"), "uploading shows the 40% text");
    ui::Node* clamped = find_by_role(*over, "status");
    check(clamped != nullptr && aria(*clamped, "aria-label") == "Uploading 100%",
          "progress 150 clamps to Uploading 100%");
    check(has_text(*over, "100%"), "progress 150 shows the 100% text");
    check(find_by_role(*idle, "status") == nullptr, "idle draws no upload status");

    // Removable: a named button whose click calls onRemove (FR5, AR2).
    ui::Node* remove = find_by_role(*removable, "button");
    check(remove != nullptr && aria(*remove, "aria-label") == "Remove photo",
          "the remove button is named Remove photo");
    check(find_by_role(*idle, "button") == nullptr, "idle draws no remove button");
    ui::Event click;
    click.type = ui::EventType::Click;
    if (remove != nullptr) {
        ui::dispatch_event_to(*remove, click);
    }
    host.update();
    check(has_text(root, "1"), "clicking remove calls onRemove once");

    if (failures == 0) {
        tessera::testing::out() << "library_thumbnail_states: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
