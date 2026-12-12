// SPDX-License-Identifier: MIT

// The compiled `Path` payload at runtime (split from `codegen_vector_payload_tests` when that
// file neared the 500-line limit): the generated VectorIcon builds two `Path` nodes whose
// payloads name the synthesized assets, the bundle resolves the exact document bytes, and the
// existing SVG loader decodes the document the paint chain paints from.

#include "VectorIcon.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_svg.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "vicon_vector_assets.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

// The exact document the fixture's explicit `Path` synthesizes (mirrors the payload test).
constexpr std::string_view kExplicitSvg =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
    "<path d=\"M4 4 L20 4 L20 20 Z\" fill=\"#2e8b57\" stroke=\"#102030\" stroke-width=\"2\"/>"
    "</svg>";

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(const std::string& actual, const std::string& expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    ui::Node scene(1000);
    vicon::VectorIcon component;
    component.build(scene);
    check(scene.children().size() == 1, "the component builds one root child");
    if (scene.children().empty()) {
        return 1;
    }
    ui::Node& root = *scene.children()[0];
    check(root.children().size() == 2, "the root holds the two `Path` nodes");
    if (root.children().size() != 2) {
        return 1;
    }

    // 1. The payload reached the node: kind Vector and the synthesized asset name.
    ui::Node& explicit_view = *root.children()[0];
    check(explicit_view.element_kind() == "Path", "the explicit node is a `Path`");
    const auto& data = explicit_view.paint_data();
    check(data.has_value(), "the explicit `Path` carries a paint payload");
    if (data.has_value()) {
        check(data->kind == ui::PaintKind::Vector, "the payload kind is Vector");
        check_eq(std::string(data->vector().asset), "vector/VectorIcon/2.svg",
                 "the payload names the synthesized asset");
    }
    bool labelled = false;
    for (const ui::Node::AriaAttribute& attribute : explicit_view.aria_attributes()) {
        if (attribute.name == "aria-label") {
            labelled = attribute.value == "Logo";
        }
    }
    check(labelled, "the `label` prop is the node's accessible name");

    ui::Node& default_view = *root.children()[1];
    const auto& default_data = default_view.paint_data();
    check(default_data.has_value() && default_data->kind == ui::PaintKind::Vector,
          "the defaults-only `Path` carries a Vector payload");
    if (default_data.has_value()) {
        check_eq(std::string(default_data->vector().asset), "vector/VectorIcon/3.svg",
                 "the defaults-only payload names its own asset");
    }

    // 2. The asset resolves through the generated bundle, with the exact document bytes.
    const auto bundle = vicon::gen::vector_assets::bundle();
    const auto asset = bundle.find("vector/VectorIcon/2.svg");
    check(asset.has_value(), "the synthesized asset resolves through the bundle");
    if (asset.has_value()) {
        check_eq(
            std::string(reinterpret_cast<const char*>(asset->bytes.data()), asset->bytes.size()),
            std::string(kExplicitSvg), "the bundled bytes are the synthesized document");
        check_eq(std::string(asset->mime), std::string("image/svg+xml"), "the MIME hint is SVG");
    }
    check(bundle.size() == 2, "the bundle holds one asset per `Path` node");

    // 3. The document decodes through the existing SVG loader (the paint chain's first step).
    if (tessera::rendering::path::svg_backend_available()) {
        tessera::rendering::path::SvgDocumentCache cache;
        const auto document =
            tessera::ui::assets::load_asset_svg(bundle, "vector/VectorIcon/2.svg", cache);
        check(document.has_value(), "the synthesized SVG decodes through load_asset_svg");
        if (document.has_value()) {
            check((*document)->shapes.size() == 1, "the document holds one path shape");
            check((*document)->width == 24 && (*document)->height == 24,
                  "the decoded document size is the viewBox size");
        }
    } else {
        std::cout << "vector decode check skipped: no SVG backend in this build\n";
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "vector runtime tests passed\n";
    return 0;
}
