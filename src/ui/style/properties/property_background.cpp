// SPDX-License-Identifier: MIT

#include "property_background.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/gradient_parse.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"

#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

// Splits at top-level commas, so the commas inside `rgba(0, 0, 0, .2)` and inside a gradient's stop
// list stay part of their layer.
std::vector<std::string_view> layers_of(std::string_view text) {
    std::vector<std::string_view> parts;
    int depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            if (text[i] == '(') {
                ++depth;
            } else if (text[i] == ')') {
                --depth;
            }
        }
        if (i == text.size() || (text[i] == ',' && depth == 0)) {
            const std::string_view part = trim(text.substr(start, i - start));
            if (!part.empty()) {
                parts.push_back(part);
            }
            start = i + 1;
        }
    }
    return parts;
}

// Splits at whitespace outside parentheses, so `rgba(0, 0, 0, .2)` and a whole `linear-gradient()`
// stay one component.
std::vector<std::string_view> components_of(std::string_view text) {
    std::vector<std::string_view> parts;
    int depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool end = i == text.size();
        if (!end && text[i] == '(') {
            ++depth;
        } else if (!end && text[i] == ')') {
            --depth;
        }
        if (end || (depth == 0 && std::isspace(static_cast<unsigned char>(text[i])) != 0)) {
            if (i > start) {
                parts.push_back(text.substr(start, i - start));
            }
            start = i + 1;
        }
    }
    return parts;
}

bool is_repeat_keyword(const std::string& word) {
    return word == "repeat-x" || word == "repeat-y" || word == "repeat" || word == "space" ||
           word == "round" || word == "no-repeat";
}

// `background-origin`, `background-clip` and `background-attachment` are outside V1 (the design
// note, background-layer-geometry.md section 3.3): their keywords reject the shorthand whole rather
// than being misread as a position or a size.
bool is_unsupported_background_keyword(const std::string& word) {
    return word == "border-box" || word == "padding-box" || word == "content-box" ||
           word == "text" || word == "local" || word == "scroll" || word == "fixed";
}

// The slash separates the position from the size; it is spaced out (outside parentheses, so the
// slash in rgb(0 0 0 / .5) stays) so the component split sees it as its own word.
std::string space_slashes(std::string_view text) {
    std::string out;
    int depth = 0;
    for (const char c : text) {
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        }
        if (c == '/' && depth == 0) {
            out += " / ";
        } else {
            out += c;
        }
    }
    return out;
}

struct Layer {
    std::string image = "none";
    std::string position;
    std::string size;
    std::string repeat;
    std::string color;
};

void join(std::string& list, const std::string& word) {
    list += list.empty() ? word : " " + word;
}

void append(std::string& list, const std::string& value, std::size_t index) {
    if (index != 0) {
        list += ", ";
    }
    list += value;
}

} // namespace

std::vector<std::string_view> split_layer_components(std::string_view text) {
    return components_of(text);
}

bool is_window_backdrop_value(std::string_view text) {
    const std::string value = lower(text);
    return value == "none" || value == "auto" || value == "mica" || value == "acrylic" ||
           value == "blur";
}

PropertyExpansionResult expand_background_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const auto reject = [&](std::string message) {
        result.declarations.clear();
        result.diagnostics.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue,
                                                     declaration.offset, "background",
                                                     std::move(message)});
        return result;
    };

    // CSS Backgrounds 3 section 2.1: `background` is `<bg-layer># , <final-bg-layer>`, where a
    // layer is `<image> || <position> [ / <size> ]? || <repeat-style>` plus the origin/clip/
    // attachment components V1 does not implement, and only the final layer may carry the colour.
    // Every layer emits all five longhands, so unnamed components reset to their initial values.
    const std::vector<std::string_view> layers = layers_of(declaration.value);
    if (layers.empty()) {
        return reject("background needs a colour, a gradient or none");
    }
    if (layers.size() > kMaxBackgroundLayers) {
        return reject("too many background layers; at most 8 are supported");
    }

    std::vector<Layer> parsed;
    parsed.reserve(layers.size());
    for (std::size_t index = 0; index < layers.size(); ++index) {
        const bool final_layer = index + 1 == layers.size();
        Layer layer;
        bool have_image = false;
        bool have_color = false;
        bool after_slash = false;
        int repeat_words = 0;
        // The components view into this string, so it must outlive the loop.
        const std::string spaced = space_slashes(layers[index]);
        for (const std::string_view component : components_of(spaced)) {
            const std::string word = lower(component);
            if (is_gradient_function(component)) {
                if (have_image) {
                    return reject("a background layer carries at most one image");
                }
                if (!parse_gradient(component)) {
                    return reject("unsupported gradient in background; only linear-gradient() or "
                                  "radial-gradient() (optionally repeating-) with 2 to 8 colour "
                                  "stops is supported");
                }
                have_image = true;
                layer.image = std::string(component);
            } else if (word == "none") {
                if (have_image) {
                    return reject("a background layer carries at most one image");
                }
                have_image = true;
                layer.image = "none";
            } else if (word == "/") {
                if (after_slash || layer.position.empty()) {
                    return reject("a background layer's / needs a position before it and a size "
                                  "after");
                }
                after_slash = true;
            } else if (is_repeat_keyword(word)) {
                const bool axis_word = word == "repeat-x" || word == "repeat-y";
                if (repeat_words == 2 || (repeat_words == 1 && axis_word) ||
                    layer.repeat == "repeat-x" || layer.repeat == "repeat-y") {
                    return reject("a background layer carries one repeat style");
                }
                ++repeat_words;
                join(layer.repeat, word);
            } else if (is_unsupported_background_keyword(word)) {
                return reject("background-origin, background-clip and background-attachment are "
                              "not supported in V1; the whole declaration is ignored");
            } else if (parse_color(component).ok) {
                if (!final_layer) {
                    return reject("a background colour is only allowed on the final layer");
                }
                if (have_color) {
                    return reject("a background layer carries at most one colour");
                }
                have_color = true;
                layer.color = std::string(component);
            } else if (after_slash) {
                join(layer.size, word);
            } else {
                join(layer.position, word);
            }
        }
        if (after_slash && layer.size.empty()) {
            return reject("a background layer's / needs a size after it");
        }
        if ((!layer.position.empty() && !parse_layer_position(layer.position)) ||
            (!layer.size.empty() && !parse_layer_size(layer.size)) ||
            (!layer.repeat.empty() && !parse_layer_repeat(layer.repeat))) {
            return reject("unsupported background layer '" + std::string(layers[index]) +
                          "'; position takes 1 to 4 keyword/px/% values, size takes auto, cover, "
                          "contain or 1 to 2 px/% values, repeat takes repeat-x, repeat-y or 1 to "
                          "2 of repeat, space, round, no-repeat");
        }
        parsed.push_back(std::move(layer));
    }

    std::string images;
    std::string positions;
    std::string sizes;
    std::string repeats;
    std::string color = "transparent";
    for (std::size_t index = 0; index < parsed.size(); ++index) {
        const Layer& layer = parsed[index];
        append(images, layer.image.empty() ? std::string("none") : layer.image, index);
        append(positions, layer.position.empty() ? std::string("0% 0%") : layer.position, index);
        append(sizes, layer.size.empty() ? std::string("auto") : layer.size, index);
        append(repeats, layer.repeat.empty() ? std::string("repeat") : layer.repeat, index);
        if (!layer.color.empty()) {
            color = layer.color;
        }
    }
    const auto emit = [&](const char* property, std::string value) {
        result.declarations.push_back(
            Declaration{property, std::move(value), declaration.important, declaration.offset});
    };
    emit("background-image", std::move(images));
    emit("background-position", std::move(positions));
    emit("background-size", std::move(sizes));
    emit("background-repeat", std::move(repeats));
    emit("background-color", std::move(color));
    return result;
}

} // namespace tessera::ui::style
