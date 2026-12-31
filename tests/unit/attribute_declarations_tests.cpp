// SPDX-License-Identifier: MIT

// The `-attr-<property>` declarations codegen writes for a `Path`'s `var()` paint and dash array:
// ranked as a browser ranks a presentation attribute, under every declaration of the node and over
// an inherited value.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

namespace style = tessera::ui::style;
using tessera::ui::Node;

int failures = 0;

// The computed `fill` of a child (class `path`) that carries the attribute `fill="var(--ink)"`.
void expect_fill(std::string_view css, std::string_view inline_fill, int red, int green, int blue,
                 int alpha, std::string_view what,
                 std::string_view attribute = "var(--ink, #000000)") {
    Node root(1);
    root.set_class_name("root");
    Node& path = root.add_child(std::make_unique<Node>(2));
    path.set_class_name("path");
    path.set_inline_style_text("-attr-fill", attribute);
    if (!inline_fill.empty()) {
        path.set_inline_style_text("fill", inline_fill);
    }
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(css);
    style::SceneStyleTree tree(root);
    const style::ComputedStyle computed = tree.compute(sheet, path);
    const auto color = computed.typed_color(style::PropertyId::Fill);
    const auto byte = [](float channel) { return static_cast<int>(channel * 255.0f + 0.5f); };
    if (!color || byte(color->r) != red || byte(color->g) != green || byte(color->b) != blue ||
        byte(color->a) != alpha) {
        const auto text = computed.find("fill");
        tessera::testing::err() << "attribute_declarations: " << what << ": fill is "
                                << (text != nullptr ? std::string(*text) : std::string("unset"))
                                << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    expect_fill(".root { --ink: #ff0000; }", "", 255, 0, 0, 255, "the variable resolves");
    expect_fill(".root { --ink: #ff0000; fill: #00ff00; }", "", 255, 0, 0, 255,
                "the attribute beats an inherited fill");
    expect_fill(".root { --ink: #ff0000; } .path { fill: #0000ff; }", "", 0, 0, 255, 255,
                "a rule of the node beats the attribute");
    expect_fill(".root { --ink: #ff0000; }", "#00ff00", 0, 255, 0, 255,
                "an inline fill beats the attribute");
    expect_fill("", "", 0, 0, 0, 255, "an undefined variable paints the fallback");
    expect_fill(".root { --ink: #ff0000; }", "", 255, 0, 0, 128, "the opacity is mixed in",
                "color-mix(in srgb, var(--ink, #000000) 50%, transparent)");
    return failures == 0 ? 0 : 1;
}
