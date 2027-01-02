// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/z_order.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::animation {
namespace {

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::optional<std::string> inline_value(const ui::Node& node, std::string_view name) {
    std::optional<std::string> found;
    for (const ui::Node::InlineStyleDeclaration& declaration : node.inline_style()) {
        if (declaration.name() != name) {
            continue;
        }
        // ADR-085 slice 7c: a typed declaration stores no text; derive it on demand. A borrowed
        // text declaration is copied because the typed path below may materialise a temporary.
        found = declaration.is_typed() ? style::inline_value_text(declaration.typed())
                                       : std::string(declaration.value());
    }
    return found;
}

// Owns its three strings: the computed-style path borrows from the style, the inline fallback may
// materialise a typed keyword's text on demand. Capture runs once per transition side, not per
// frame, so the small copies cost nothing on the hot path.
struct Properties {
    std::string name;
    std::string fit;
    std::string clip;
};

Properties properties_of(const ui::Node& node, SharedElementStyleSource styles) {
    if (styles.resolve != nullptr) {
        const style::ComputedStyle& computed = styles.resolve(styles.context, node);
        return Properties{
            std::string(computed.find("view-transition-name").value_or("none")),
            std::string(computed.find("view-transition-fit").value_or("auto")),
            std::string(computed.find("view-transition-clip").value_or("none")),
        };
    }
    return Properties{
        inline_value(node, "view-transition-name").value_or("none"),
        inline_value(node, "view-transition-fit").value_or("auto"),
        inline_value(node, "view-transition-clip").value_or("none"),
    };
}

bool valid_name(std::string_view name) {
    if (name.empty() || name == "none" || name == "root") {
        return false;
    }
    for (const char c : name) {
        const auto byte = static_cast<unsigned char>(c);
        if (std::isalnum(byte) == 0 && c != '-' && c != '_') {
            return false;
        }
    }
    return true;
}

bool intersects_window(const SharedElementRect& rect, const SharedElementCaptureOptions& options) {
    if (options.window_width <= 0.0f || options.window_height <= 0.0f) {
        return true;
    }
    return rect.x < options.window_width && rect.y < options.window_height &&
           rect.x + rect.width > 0.0f && rect.y + rect.height > 0.0f;
}

SharedElementRect to_rect(const rendering::rhi::Rect& rect) {
    return SharedElementRect{rect.x, rect.y, rect.width, rect.height};
}

void collect(const ui::Node& node, SharedElementStyleSource styles,
             SharedElementCaptureOptions options, SharedElementSnapshot& out, int& order,
             std::vector<SharedElementAncestor>& ancestors) {
    if (!node.rendered()) {
        return;
    }
    const Properties props = properties_of(node, styles);
    const std::string_view name = trimmed(props.name);
    if (valid_name(name)) {
        const SharedElementRect rect = to_rect(node.world_bounds());
        if (rect.width > 0.0f && rect.height > 0.0f && intersects_window(rect, options)) {
            SharedElementCapture capture;
            capture.name = std::string(name);
            capture.node_id = node.id();
            capture.rect = rect;
            const std::optional<SharedElementFit> fit =
                parse_shared_element_fit(trimmed(props.fit));
            const bool image = node.element_kind() == ui::ElementKind::Image;
            capture.image = image;
            capture.fit = fit.value_or(SharedElementFit::Auto);
            if (capture.fit == SharedElementFit::Auto) {
                capture.fit = image ? SharedElementFit::Cover : SharedElementFit::Fill;
            }
            capture.clip =
                parse_shared_element_clip(trimmed(props.clip)).value_or(SharedElementClip::None);
            capture.paint_order = order++;
            capture.ancestors = ancestors;
            out.elements.push_back(std::move(capture));
        }
    }
    const rendering::rhi::Rect box = node.world_bounds();
    ancestors.push_back(SharedElementAncestor{node.id(), to_rect(box)});
    // Paint order, z-index included: a raised bar stays above the group that grows under it.
    for_each_by_z(node.live_children(), false, [&](const ui::Node& child) {
        collect(child, styles, options, out, order, ancestors);
        return false;
    });
    ancestors.pop_back();
}

} // namespace

std::optional<SharedElementFit> parse_shared_element_fit(std::string_view text) {
    const std::string word = lowered(trimmed(text));
    if (word == "auto") {
        return SharedElementFit::Auto;
    }
    if (word == "fill") {
        return SharedElementFit::Fill;
    }
    if (word == "cover") {
        return SharedElementFit::Cover;
    }
    if (word == "contain") {
        return SharedElementFit::Contain;
    }
    return std::nullopt;
}

std::optional<SharedElementClip> parse_shared_element_clip(std::string_view text) {
    const std::string word = lowered(trimmed(text));
    if (word == "none") {
        return SharedElementClip::None;
    }
    if (word == "common-ancestor") {
        return SharedElementClip::CommonAncestor;
    }
    return std::nullopt;
}

std::string_view shared_element_fit_name(SharedElementFit fit) noexcept {
    switch (fit) {
    case SharedElementFit::Auto:
        return "auto";
    case SharedElementFit::Fill:
        return "fill";
    case SharedElementFit::Cover:
        return "cover";
    case SharedElementFit::Contain:
        return "contain";
    }
    return "auto";
}

std::string_view shared_element_clip_name(SharedElementClip clip) noexcept {
    switch (clip) {
    case SharedElementClip::None:
        return "none";
    case SharedElementClip::CommonAncestor:
        return "common-ancestor";
    }
    return "none";
}

SharedElementSnapshot capture_shared_elements(const ui::Node& root, SharedElementStyleSource styles,
                                              SharedElementCaptureOptions options) {
    SharedElementSnapshot snapshot;
    int order = 0;
    std::vector<SharedElementAncestor> ancestors;
    ancestors.reserve(16);
    collect(root, styles, options, snapshot, order, ancestors);
    return snapshot;
}

} // namespace tessera::ui::animation
