// SPDX-License-Identifier: MIT

// Overlay spotlight decorations and stable-id anchor lookup (docs/specs/overlays-and-layers-v1.md
// section 10, issue #1616): the scrim cutout, the anchor ring, and the element-id search that skips
// the host's own layer subtrees.

#include "overlay_entry.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>

namespace tessera::ui {

namespace overlay_detail {

namespace {

void keyword(Node& node, style::PropertyId property, std::string_view value) {
    node.set_inline_style(property, style::inline_keyword_value(value));
}

void px(Node& node, style::PropertyId property, float value) {
    node.set_inline_style(property, style::ComputedValue::px(value));
}

void fill_window(Node& node) {
    keyword(node, style::PropertyId::Position, "absolute");
    px(node, style::PropertyId::Left, 0.0f);
    px(node, style::PropertyId::Top, 0.0f);
    px(node, style::PropertyId::Right, 0.0f);
    px(node, style::PropertyId::Bottom, 0.0f);
}

void set_border_sides(Node& node, float width, const style::ColorRgba& color) {
    const auto inline_color = style::inline_color_value(color);
    const auto inline_width = style::ComputedValue::px(width);
    node.set_inline_style(style::PropertyId::BorderTopWidth, inline_width);
    node.set_inline_style(style::PropertyId::BorderRightWidth, inline_width);
    node.set_inline_style(style::PropertyId::BorderBottomWidth, inline_width);
    node.set_inline_style(style::PropertyId::BorderLeftWidth, inline_width);
    keyword(node, style::PropertyId::BorderTopStyle, "solid");
    keyword(node, style::PropertyId::BorderRightStyle, "solid");
    keyword(node, style::PropertyId::BorderBottomStyle, "solid");
    keyword(node, style::PropertyId::BorderLeftStyle, "solid");
    node.set_inline_style(style::PropertyId::BorderTopColor, inline_color);
    node.set_inline_style(style::PropertyId::BorderRightColor, inline_color);
    node.set_inline_style(style::PropertyId::BorderBottomColor, inline_color);
    node.set_inline_style(style::PropertyId::BorderLeftColor, inline_color);
}

} // namespace

Node* find_anchor(Node& root, const std::array<Node*, kOverlayLayerCount>& layers,
                  std::string_view id) {
    if (id.empty()) {
        return nullptr;
    }
    for (const auto& child : root.live_children()) {
        bool is_layer = false;
        for (const Node* layer : layers) {
            is_layer = is_layer || layer == child.get();
        }
        if (is_layer) {
            continue;
        }
        if (Node* const found = find_by_element_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

std::unique_ptr<Node> make_scrim(const OverlaySpec& spec, NodeId scrim_id,
                                 const std::array<NodeId, 4>& strip_ids,
                                 std::array<Node*, 4>& strips_out) {
    auto scrim = std::make_unique<Node>(scrim_id);
    scrim->set_class_name("tessera-overlay-scrim");
    fill_window(*scrim);
    // The wrapper takes every hit the content does not, so the base and lower layers stay inert
    // for the pointer even inside the visual cutout.
    keyword(*scrim, style::PropertyId::PointerEvents, "auto");
    if (!spec.spotlight.cutout) {
        scrim->set_inline_style(style::PropertyId::BackgroundColor,
                                style::inline_color_value(spec.spotlight.scrim_color));
        return scrim;
    }
    const auto strip_color = style::inline_color_value(spec.spotlight.scrim_color);
    for (std::size_t index = 0; index < strips_out.size(); ++index) {
        auto strip = std::make_unique<Node>(strip_ids[index]);
        strip->set_class_name("tessera-overlay-scrim-strip");
        keyword(*strip, style::PropertyId::Position, "absolute");
        px(*strip, style::PropertyId::Left, 0.0f);
        px(*strip, style::PropertyId::Top, 0.0f);
        px(*strip, style::PropertyId::Width, 0.0f);
        px(*strip, style::PropertyId::Height, 0.0f);
        keyword(*strip, style::PropertyId::PointerEvents, "none");
        strip->set_inline_style(style::PropertyId::BackgroundColor, strip_color);
        strips_out[index] = strip.get();
        scrim->add_child(std::move(strip));
    }
    return scrim;
}

std::unique_ptr<Node> make_ring(const OverlaySpec& spec, NodeId ring_id) {
    auto ring = std::make_unique<Node>(ring_id);
    ring->set_class_name("tessera-overlay-ring");
    keyword(*ring, style::PropertyId::Position, "absolute");
    px(*ring, style::PropertyId::Left, 0.0f);
    px(*ring, style::PropertyId::Top, 0.0f);
    px(*ring, style::PropertyId::Width, 0.0f);
    px(*ring, style::PropertyId::Height, 0.0f);
    keyword(*ring, style::PropertyId::PointerEvents, "none");
    keyword(*ring, style::PropertyId::Display, "none");
    keyword(*ring, style::PropertyId::BoxSizing, "border-box");
    set_border_sides(*ring, spec.spotlight.ring_width, spec.spotlight.ring_color);
    if (spec.spotlight.radius > 0.0f) {
        const auto radius = style::ComputedValue::px(spec.spotlight.radius);
        ring->set_inline_style(style::PropertyId::BorderTopLeftRadius, radius);
        ring->set_inline_style(style::PropertyId::BorderTopRightRadius, radius);
        ring->set_inline_style(style::PropertyId::BorderBottomLeftRadius, radius);
        ring->set_inline_style(style::PropertyId::BorderBottomRightRadius, radius);
    }
    return ring;
}

} // namespace overlay_detail

} // namespace tessera::ui
