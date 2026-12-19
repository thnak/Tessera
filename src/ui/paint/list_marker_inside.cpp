// SPDX-License-Identifier: MIT

#include "paint_list_marker.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/paint/list_marker_inside.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/text/text_readers.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace tessera::ui::paint {
namespace {

bool is_text(const Node& node) {
    const auto& data = node.paint_data();
    return data && data->kind == PaintKind::Text && node.element_kind() == ElementKind::Text;
}

const Node* first_text_below(const Node& node) {
    for (const auto& child : node.live_children()) {
        if (is_text(*child)) {
            return child.get();
        }
        if (child->role_kind() == AriaRole::ListItem || child->role_kind() == AriaRole::List) {
            continue;
        }
        if (const Node* found = first_text_below(*child)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

const Node* first_item_text(const Node& item) {
    return first_text_below(item);
}

const Node* marker_host_item(const Node& text) {
    if (!is_text(text)) {
        return nullptr;
    }
    for (const Node* up = text.parent(); up != nullptr; up = up->parent()) {
        if (up->role_kind() == AriaRole::ListItem) {
            return first_item_text(*up) == &text ? up : nullptr;
        }
    }
    return nullptr;
}

std::optional<InsideMarker> inside_marker(const Node& text, StyleProvider& styles,
                                          text::TextAdvanceMeasure measure, const void* user) {
    const Node* item = marker_host_item(text);
    if (item == nullptr) {
        return std::nullopt;
    }
    InsideMarker marker;
    marker.item = item;
    marker.item_style = styles.compute(*item);
    const auto position = marker.item_style.keyword_or_raw(style::PropertyId::ListStylePosition);
    const auto type_value = marker.item_style.keyword_or_raw(style::PropertyId::ListStyleType);
    if (position == nullptr || type_value == nullptr ||
        !tessera::detail::equals_lower(tessera::detail::trim(*position), "inside")) {
        return std::nullopt;
    }
    const std::optional<style::ListStyleType> type = style::list_style_type_from_text(*type_value);
    std::string image;
    if (const auto image_value =
            marker.item_style.keyword_or_raw(style::PropertyId::ListStyleImage);
        image_value != nullptr) {
        if (auto parsed = style::list_style_image_from_text(*image_value)) {
            image = std::move(parsed->asset);
        }
    }
    if (!type || (*type == style::ListStyleType::None && image.empty())) {
        return std::nullopt;
    }
    marker.image = std::move(image);
    marker.type = *type;
    marker.ordinal = detail::list_item_number(*item).value;
    marker.text_style = text::text_style_from(marker.item_style, styles.font_feature_values());
    if (!marker.image.empty()) {
        // The layout cannot know whether the asset loads, so it reserves the image's box; a marker
        // that falls back to its type is drawn right-aligned inside it.
        marker.width = marker.text_style.font_size * (detail::kImageEm + detail::kShapeGapEm);
    } else if (style::is_bullet_marker(*type)) {
        marker.width = marker.text_style.font_size * (detail::kShapeEm + detail::kShapeGapEm);
    } else if (measure != nullptr) {
        text::TextStyle literal = marker.text_style;
        literal.white_space = text::WhiteSpace::Pre;
        literal.size_runs = {};
        marker.width = measure(style::list_marker_text(*type, marker.ordinal), literal, user);
    }
    // On the 1/16 px grid the layout input stores, rounded up so the marker never overhangs its
    // box.
    marker.width = std::min(std::ceil(marker.width * 16.0f), 65535.0f) / 16.0f;
    return marker;
}

} // namespace tessera::ui::paint
