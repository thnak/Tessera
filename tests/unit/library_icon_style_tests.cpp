// SPDX-License-Identifier: MIT

// The Icon look (issue #530): `packages/tessera-ui/icon.css` compiles with no diagnostics, names no
// color (the glyph takes the inherited `color`), gives both sizes a box, and flips only a
// directional icon: `ticon-mirror` scales by `--tessera-dir-sign` (1 by default, -1 where the
// computed `direction` is rtl, set by the engine), and `ticon-fixed` has no transform.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <fstream>
#include <sstream>
#include <string>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "library_icon_style: " << message << "\n";
        ++failures;
    }
}

std::string transform_of(const style::CompiledStyleSheet& sheet, const char* second_class,
                         const style::ComputedStyle* parent) {
    style::StyleNode node;
    node.set_tag("View");
    node.set_classes({"ticon", "ticon-md", second_class});
    const style::ComputedStyle computed = sheet.compute(node, parent);
    const auto value = computed.find("transform");
    return value == nullptr ? "<none>" : std::string(*value);
}

std::string width_of(const style::CompiledStyleSheet& sheet, const char* size_class,
                     const style::ComputedStyle* parent) {
    style::StyleNode node;
    node.set_tag("View");
    node.set_classes({"ticon", size_class});
    const style::ComputedStyle computed = sheet.compute(node, parent);
    const auto value = computed.find("width");
    return value == nullptr ? "<none>" : std::string(*value);
}

} // namespace

int main() {
    std::ifstream in(TESSERA_ICON_CSS, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    const std::string css = text.str();
    check(!css.empty(), "icon.css is readable");
    check(css.find("color:") == std::string::npos, "icon.css names no color");

    // The theme supplies the size tokens (issue #618); the box resolves them through var().
    const std::string themed = "View { --size-icon-sm: 16px; --size-icon-md: 20px; }\n" + css;
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(themed);
    check(sheet.diagnostics().empty(), "icon.css compiles with no diagnostics");
    for (const style::StyleDiagnostic& diagnostic : sheet.diagnostics()) {
        tessera::testing::err() << "  " << diagnostic.property << ": " << diagnostic.message
                                << "\n";
    }
    style::StyleNode root;
    root.set_tag("View");
    const style::ComputedStyle root_style = sheet.compute(root, nullptr);

    check(width_of(sheet, "ticon-sm", &root_style) == "16px",
          "sm is --size-icon-sm: " + width_of(sheet, "ticon-sm", &root_style));
    check(width_of(sheet, "ticon-md", &root_style) == "20px",
          "md is --size-icon-md: " + width_of(sheet, "ticon-md", &root_style));

    style::ComputedStyle rtl_root;
    rtl_root.set("direction", "rtl");
    // An ltr island inside an rtl root: the parent still carries the inherited signal.
    style::ComputedStyle ltr_island;
    ltr_island.set("direction", "ltr");
    ltr_island.set("--tessera-dir-sign", "-1");
    check(transform_of(sheet, "ticon-mirror", &ltr_island) == "scaleX(1)",
          "an ltr island inside an rtl root does not flip: " +
              transform_of(sheet, "ticon-mirror", &ltr_island));
    check(transform_of(sheet, "ticon-mirror", nullptr) == "scaleX(1)",
          "a directional icon is not flipped by default: " +
              transform_of(sheet, "ticon-mirror", nullptr));
    check(transform_of(sheet, "ticon-mirror", &rtl_root) == "scaleX(-1)",
          "a directional icon flips where direction is rtl: " +
              transform_of(sheet, "ticon-mirror", &rtl_root));
    check(transform_of(sheet, "ticon-fixed", &rtl_root) == "none" ||
              transform_of(sheet, "ticon-fixed", &rtl_root) == "<none>",
          "a non-directional icon never flips: " + transform_of(sheet, "ticon-fixed", &rtl_root));

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "library_icon_style: ok\n";
    return 0;
}
