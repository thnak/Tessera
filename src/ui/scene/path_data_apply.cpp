// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
#include <utility>

namespace tessera::ui {

namespace {

// A path of no length keeps the dash in path units: there is nothing to scale against.
float dash_scale_for(const style::PathDataValue& path, float path_length) noexcept {
    const float length = style::path_data_length(path);
    return path_length > 0.0f && length > 0.0f ? length / path_length : 1.0f;
}

} // namespace

void apply_path_data(Node& node, std::string_view data) {
    if (!node.paint_data().has_value()) {
        return;
    }
    auto parsed = std::make_shared<style::PathDataValue>();
    if (!data.empty()) {
        style::PathDataParseResult result = style::path_data_from_text(data);
        if (result.ok()) {
            *parsed = std::move(result.value);
        }
    }
    PaintData paint = *node.paint_data();
    PaintImageExtras& extras = paint.image_mut().extras_mut();
    if (extras.path_length > 0.0f) {
        extras.dash_scale = dash_scale_for(*parsed, extras.path_length);
    }
    extras.vector_path = std::move(parsed);
    node.set_paint_data(std::move(paint));
}

void set_path_length(Node& node, std::string_view data, float path_length) {
    if (!node.paint_data().has_value()) {
        return;
    }
    PaintData paint = *node.paint_data();
    PaintImageExtras& extras = paint.image_mut().extras_mut();
    extras.path_length = path_length;
    if (!data.empty()) {
        const style::PathDataParseResult result = style::path_data_from_text(data);
        if (result.ok()) {
            extras.dash_scale = dash_scale_for(result.value, path_length);
        }
    }
    node.set_paint_data(std::move(paint));
}

} // namespace tessera::ui
