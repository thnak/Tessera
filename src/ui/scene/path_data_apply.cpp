// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
#include <utility>

namespace tessera::ui {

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
    paint.image_mut().extras_mut().vector_path = std::move(parsed);
    node.set_paint_data(std::move(paint));
}

} // namespace tessera::ui
