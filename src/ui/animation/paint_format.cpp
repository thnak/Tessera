// SPDX-License-Identifier: MIT
//
// CSS text formatters for the typed paint-only aggregate interpolators (ADR-085 slice 7), split
// out of paint_typed.cpp for the source-size budget. The output matches the precision contract of
// the old text interpolators (%.4f numbers, css-round colours).

#include "animation_paint_values.hpp"
#include "tessera/foundation/value/color_value.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace tessera::ui::animation {
namespace {

using style::BackgroundLayer;
using style::BackgroundLayerKind;
using style::BackgroundLayerList;
using style::BoxShadowListValue;
using style::BoxShadowValue;
using style::GradientValue;
using style::LayerPosition;
using style::LayerPositionAxis;
using style::LayerPositionList;
using style::LayerRepeat;
using style::LayerRepeatKind;
using style::LayerRepeatList;
using style::LayerSize;
using style::LayerSizeList;
using style::TextShadowListValue;
using style::TextShadowValue;

void format_number_into(std::string& out, double value) {
    if (std::abs(value) < 0.00005) {
        value = 0.0;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    std::size_t length = std::strlen(buffer);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    if (length == 0) {
        out.push_back('0');
        return;
    }
    out.append(buffer, length);
}

void format_length_into(std::string& out, float value) {
    format_number_into(out, value);
    out += "px";
}

void format_percentage_into(std::string& out, float fraction) {
    format_number_into(out, static_cast<double>(fraction) * 100.0);
    out.push_back('%');
}

void append_shadow_text(std::string& text, const BoxShadowValue& layer, bool text_shadow) {
    if (layer.inset) {
        text += "inset ";
    }
    format_length_into(text, layer.offset_x);
    text += ' ';
    format_length_into(text, layer.offset_y);
    text += ' ';
    format_length_into(text, layer.blur);
    if (!text_shadow) {
        text += ' ';
        format_length_into(text, layer.spread);
    }
    text += ' ';
    std::string color;
    style::format_color_into(color, layer.color);
    text += color;
}

} // namespace

void format_box_shadow_typed_into(std::string& out, const BoxShadowListValue& value) {
    out.clear();
    if (value.count == 0) {
        out = "none";
        return;
    }
    for (std::size_t index = 0; index < value.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        append_shadow_text(out, value.items[index], false);
    }
}

void format_text_shadow_typed_into(std::string& out, const TextShadowListValue& value) {
    out.clear();
    if (value.count == 0) {
        out = "none";
        return;
    }
    for (std::size_t index = 0; index < value.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        const TextShadowValue& layer = value.items[index];
        format_length_into(out, layer.offset_x);
        out += ' ';
        format_length_into(out, layer.offset_y);
        out += ' ';
        format_length_into(out, layer.blur);
        out += ' ';
        std::string color;
        style::format_color_into(color, layer.color);
        out += color;
    }
}

void format_background_image_typed_into(std::string& out, const BackgroundLayerList& value) {
    out.clear();
    if (value.count == 0) {
        out = "none";
        return;
    }
    for (std::size_t index = 0; index < value.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        const BackgroundLayer& layer = value.layers[index];
        if (layer.kind == BackgroundLayerKind::None) {
            out += "none";
            continue;
        }
        const GradientValue& gradient = layer.gradient;
        if (gradient.repeating) {
            out += "repeating-";
        }
        if (gradient.kind == GradientValue::Kind::Linear) {
            out += "linear-gradient(";
            format_number_into(out, gradient.linear.angle_degrees);
            out += "deg, ";
            for (std::size_t stop = 0; stop < gradient.linear.stop_count; ++stop) {
                if (stop != 0) {
                    out += ", ";
                }
                std::string color;
                style::format_color_into(color, gradient.linear.stops[stop].color);
                out += color;
                out += ' ';
                format_percentage_into(out, gradient.linear.stops[stop].offset);
            }
            out += ')';
        } else if (gradient.kind == GradientValue::Kind::Radial) {
            const style::RadialGradientValue& radial = gradient.radial;
            out += radial.shape == style::RadialShape::Circle ? "radial-gradient(circle "
                                                              : "radial-gradient(ellipse ";
            format_length_into(out, radial.radius_x);
            out += ' ';
            format_length_into(out, radial.radius_y);
            out += " at ";
            format_percentage_into(out, radial.position.x);
            out += ' ';
            format_percentage_into(out, radial.position.y);
            out += ", ";
            for (std::size_t stop = 0; stop < radial.stop_count; ++stop) {
                if (stop != 0) {
                    out += ", ";
                }
                std::string color;
                style::format_color_into(color, radial.stops[stop].color);
                out += color;
                out += ' ';
                format_percentage_into(out, radial.stops[stop].offset);
            }
            out += ')';
        } else {
            out += "none";
        }
    }
}

namespace {

void format_size_axis(std::string& out, const style::LayerLength& length) {
    if (length.kind == style::LayerLength::Kind::Auto) {
        out += "auto";
        return;
    }
    if (length.kind == style::LayerLength::Kind::Percent) {
        format_number_into(out, static_cast<double>(length.value) * 100.0);
        out += '%';
        return;
    }
    format_number_into(out, length.value);
    out += "px";
}

void format_position_axis(std::string& out, const LayerPositionAxis& axis, bool vertical) {
    if (axis.px != 0.0f) {
        const float magnitude = std::abs(axis.px);
        if (axis.fraction == 1.0f) {
            out += vertical ? "bottom " : "right ";
            format_length_into(out, magnitude);
        } else {
            if (axis.fraction != 0.0f) {
                format_percentage_into(out, axis.fraction);
                out += ' ';
            }
            format_length_into(out, axis.px);
        }
        return;
    }
    format_percentage_into(out, axis.fraction);
}

} // namespace

void format_background_size_typed_into(std::string& out, const LayerSizeList& value) {
    out.clear();
    for (std::size_t index = 0; index < value.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        const LayerSize& size = value.values[index];
        if (size.cover) {
            out += "cover";
            continue;
        }
        if (size.contain) {
            out += "contain";
            continue;
        }
        if (size.width.kind == style::LayerLength::Kind::Auto &&
            size.height.kind == style::LayerLength::Kind::Auto) {
            out += "auto";
            continue;
        }
        format_size_axis(out, size.width);
        if (size.height.kind != style::LayerLength::Kind::Auto) {
            out += ' ';
            format_size_axis(out, size.height);
        }
    }
    if (value.count == 0) {
        out = "auto";
    }
}

void format_background_position_typed_into(std::string& out, const LayerPositionList& value) {
    out.clear();
    for (std::size_t index = 0; index < value.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        const LayerPosition& position = value.values[index];
        format_position_axis(out, position.x, false);
        out += ' ';
        format_position_axis(out, position.y, true);
    }
    if (value.count == 0) {
        out = "0% 0%";
    }
}

void format_background_repeat_typed_into(std::string& out, const LayerRepeatList& value) {
    out.clear();
    const auto word = [](LayerRepeatKind kind) -> const char* {
        switch (kind) {
        case LayerRepeatKind::Repeat:
            return "repeat";
        case LayerRepeatKind::Space:
            return "space";
        case LayerRepeatKind::Round:
            return "round";
        case LayerRepeatKind::NoRepeat:
            return "no-repeat";
        }
        return "repeat";
    };
    if (value.count == 0) {
        out = "repeat";
        return;
    }
    for (std::size_t index = 0; index < value.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        const LayerRepeat& repeat = value.values[index];
        out += word(repeat.x);
        out += ' ';
        out += word(repeat.y);
    }
}

} // namespace tessera::ui::animation
