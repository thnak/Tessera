// SPDX-License-Identifier: MIT

#include "parity_driver.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <memory>
#include <utility>

namespace tessera::layout_parity {

namespace {

using ui::layout::LayoutEngine;
using ui::layout::LayoutInput;
using ui::layout::LayoutResult;
using ui::layout::LayoutViewport;

std::expected<std::shared_ptr<const ui::text::TextMeasurer>, std::string>
make_measurer(Measurer kind, const std::string& font_path) {
    if (kind == Measurer::Stub) {
        return std::make_shared<ui::text::StubTextMeasurer>();
    }
    auto face = ui::text::FontFace::load_from_file(font_path);
    if (!face) {
        return std::unexpected("cannot load the font fixture '" + font_path +
                               "': " + face.error().message);
    }
    return std::make_shared<ui::text::FontTextMeasurer>(std::move(*face));
}

} // namespace

DriverFactory current_engine_factory(std::string font_path) {
    DriverFactory factory;
    factory.name = "formatting-context engine through LayoutEngine";
    factory.make = [font_path =
                        std::move(font_path)](Measurer kind) -> std::expected<Driver, std::string> {
        auto measurer = make_measurer(kind, font_path);
        if (!measurer) {
            return std::unexpected(measurer.error());
        }
        const auto engine = std::make_shared<LayoutEngine>(*measurer);
        Driver driver;
        driver.layout = [engine](const LayoutInput& root, const LayoutViewport& viewport) {
            return engine->layout(root, viewport);
        };
        driver.update = [engine](LayoutResult& result, const LayoutInput& root,
                                 const LayoutViewport& viewport) {
            engine->layout_update(result, root, viewport);
        };
        driver.subtree = [engine](const LayoutInput& root, std::uint64_t id,
                                  const LayoutViewport& viewport) {
            return engine->layout_subtree(root, id, viewport);
        };
        driver.stats = [engine] { return engine->node_stats(); };
        return driver;
    };
    return factory;
}

} // namespace tessera::layout_parity
