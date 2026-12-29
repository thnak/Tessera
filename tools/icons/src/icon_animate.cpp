// SPDX-License-Identifier: MIT

#include "icon_animate.hpp"
#include "icon_animate_parse.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

namespace tessera::icons {
namespace {

using detail::Element;

constexpr std::string_view kDiagnostic = "TESSERA_ICON_ANIMATION_UNSUPPORTED: ";

[[nodiscard]] bool is_animation_tag(std::string_view name) {
    return name == "animate" || name == "animateTransform" || name == "set" ||
           name == "animateMotion";
}

// The presentation attributes a `Path` takes as props, inherited from enclosing groups.
struct Paint {
    std::map<std::string, std::string> values{
        {"fill", "currentColor"}, {"stroke", "none"}, {"stroke-width", "1"}};
};

// The attributes a stylesheet carries for an animated path (they are not `Path` props).
constexpr std::string_view kCssBase[] = {"stroke-dasharray", "stroke-dashoffset"};

constexpr std::string_view kPaintProps[] = {"fill",           "stroke",          "stroke-width",
                                            "stroke-linecap", "stroke-linejoin", "fill-rule",
                                            "opacity",        "fill-opacity",    "stroke-opacity"};

struct Shape {
    std::string d;
    Paint paint;
    std::map<std::string, std::string> base; // CSS base values
    std::vector<const Element*> animations;
};

struct Icon {
    std::vector<Shape> shapes;
    std::string refused; // why the icon cannot be drawn at all
};

void collect(const Element& element, const Paint& inherited,
             std::map<std::string, std::string> base, std::vector<const Element*> animations,
             Icon& icon) {
    Paint paint = inherited;
    for (const auto& [name, value] : element.attributes) {
        if (std::ranges::find(kPaintProps, name) != std::end(kPaintProps)) {
            paint.values[name] = value;
        } else if (std::ranges::find(kCssBase, name) != std::end(kCssBase)) {
            base[name] = value;
        } else if (!(name == "d" && element.name == "path") && name != "id" &&
                   !(element.name.empty())) {
            icon.refused = "attribute `" + name + "` on <" + element.name + ">";
        }
    }
    for (const Element& child : element.children) {
        if (is_animation_tag(child.name)) {
            animations.push_back(&child);
        }
    }
    if (element.name == "path") {
        Shape shape;
        shape.d = element.attribute("d");
        shape.paint = paint;
        shape.base = base;
        shape.animations = animations;
        if (shape.d.empty()) {
            icon.refused = "a <path> without `d`";
        }
        icon.shapes.push_back(std::move(shape));
        return;
    }
    for (const Element& child : element.children) {
        if (is_animation_tag(child.name)) {
            continue;
        }
        if (child.name != "path" && child.name != "g") {
            icon.refused = "<" + child.name + "> element";
            continue;
        }
        collect(child, paint, base, animations, icon);
    }
}

[[nodiscard]] std::string slug(std::string_view name) {
    std::string out;
    for (const char c : name) {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        out.push_back(keep ? c : '-');
    }
    return out;
}

void append_path(std::string& tsx, const std::string& name, const std::string& class_name,
                 const Shape& shape, std::uint32_t width, std::uint32_t height) {
    const auto value = [&shape](const std::string& key) -> std::string {
        const auto found = shape.paint.values.find(key);
        return found == shape.paint.values.end() ? std::string() : found->second;
    };
    tsx += "      {name === \"" + name + "\" && (\n        <Path\n";
    tsx += "          className=\"" + class_name + "\"\n";
    tsx += "          d=\"" + shape.d + "\"\n";
    tsx +=
        "          viewBox=\"0 0 " + std::to_string(width) + " " + std::to_string(height) + "\"\n";
    tsx += "          fill=\"" + value("fill") + "\"\n";
    tsx += "          stroke=\"" + value("stroke") + "\"\n";
    tsx += "          strokeWidth={" + value("stroke-width") + "}\n";
    static constexpr std::pair<std::string_view, std::string_view> kText[] = {
        {"stroke-linecap", "strokeLinecap"},
        {"stroke-linejoin", "strokeLinejoin"},
        {"fill-rule", "fillRule"}};
    for (const auto& [attribute, prop] : kText) {
        if (const std::string text = value(std::string(attribute)); !text.empty()) {
            tsx += "          " + std::string(prop) + "=\"" + text + "\"\n";
        }
    }
    static constexpr std::pair<std::string_view, std::string_view> kNumber[] = {
        {"opacity", "opacity"},
        {"fill-opacity", "fillOpacity"},
        {"stroke-opacity", "strokeOpacity"}};
    for (const auto& [attribute, prop] : kNumber) {
        if (std::string text = value(std::string(attribute)); !text.empty()) {
            if (text.starts_with('.')) {
                text.insert(0, "0");
            }
            tsx += "          " + std::string(prop) + "={" + text + "}\n";
        }
    }
    tsx += "        />\n      )}\n";
}

} // namespace

bool has_animation(std::string_view body) {
    return body.find("<animate") != std::string_view::npos ||
           body.find("<set ") != std::string_view::npos;
}

std::string strip_animation(std::string_view body) {
    std::string out;
    std::size_t at = 0;
    while (at < body.size()) {
        const std::size_t open = body.find('<', at);
        if (open == std::string_view::npos) {
            out += body.substr(at);
            break;
        }
        out += body.substr(at, open - at);
        const std::size_t close = body.find('>', open);
        const std::size_t end = close == std::string_view::npos ? body.size() : close + 1;
        std::string_view tag = body.substr(open + 1, end - open - 1);
        const bool closing = tag.starts_with('/');
        tag.remove_prefix(closing ? 1 : 0);
        const std::string_view name = tag.substr(0, tag.find_first_of(" \n\t/>"));
        if (!is_animation_tag(name)) {
            out += body.substr(open, end - open);
        }
        at = end;
    }
    return out;
}

std::expected<AnimatedOutput, std::string>
build_animated_icons(const std::vector<AnimatedSource>& sources) {
    AnimatedOutput output;
    std::string body;
    std::string rules;
    std::string still;
    for (const AnimatedSource& source : sources) {
        const std::optional<Element> root = detail::parse_body(source.body);
        if (!root) {
            return std::unexpected(source.name + ": the icon body is not well formed");
        }
        Icon icon;
        collect(*root, Paint{}, {}, {}, icon);
        if (!icon.refused.empty()) {
            output.diagnostics.push_back(std::string(kDiagnostic) + source.name + ": " +
                                         icon.refused + "; the icon is left out");
            continue;
        }
        std::map<std::string, double> ends; // element id -> end time, for `begin="id.end"`
        std::vector<detail::ShapeCss> css;
        std::string refused;
        for (std::size_t i = 0; i < icon.shapes.size() && refused.empty(); ++i) {
            const Shape& shape = icon.shapes[i];
            const std::string name = "tai-" + slug(source.name) + "-" + std::to_string(i);
            auto built = detail::shape_css(name, shape.animations, shape.base, shape.d,
                                           source.width, source.height, ends);
            if (!built) {
                refused = built.error();
                break;
            }
            css.push_back(std::move(*built));
        }
        if (!refused.empty()) {
            output.diagnostics.push_back(std::string(kDiagnostic) + source.name + ": " + refused +
                                         "; the static first frame is drawn");
        }
        for (std::size_t i = 0; i < icon.shapes.size(); ++i) {
            const std::string name = "tai-" + slug(source.name) + "-" + std::to_string(i);
            const bool animated = refused.empty() && !css[i].rule.empty();
            append_path(body, source.name, animated ? "ticon-path " + name : "ticon-path",
                        icon.shapes[i], source.width, source.height);
            if (animated) {
                rules += css[i].rule;
                still += css[i].still;
            }
        }
    }
    output.tsx =
        "// SPDX-License-Identifier: MIT\n//\n// Generated by `tessera icons add`; do not edit.\n"
        "//\n// The animated icons as `Path` nodes animated by animated-icons.css. The "
        "`AnimatedIcon`\n// component wraps this; see docs/specs/components/AnimatedIcon.md.\n\n"
        "export type AnimatedIconGlyphProps = {\n  name: string;\n};\n\n"
        "export function AnimatedIconGlyph({ name }: AnimatedIconGlyphProps) {\n  return (\n"
        "    <View className=\"ticon-glyph\" aria-hidden={true}>\n" +
        body + "    </View>\n  );\n}\n";
    output.css = "/* SPDX-License-Identifier: MIT */\n\n/* Generated by `tessera icons add`; do "
                 "not edit. Reduced motion shows each icon's end state. */\n\n" +
                 rules + "@media (prefers-reduced-motion: reduce) {\n" + still + "}\n";
    return output;
}

} // namespace tessera::icons
