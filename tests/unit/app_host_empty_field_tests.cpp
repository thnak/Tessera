// SPDX-License-Identifier: MIT
//
// An empty text field is one line tall, as in a browser: with `box-sizing: border-box` it used to
// be only its padding and border. Measured in Chromium: 14px text on a 20px line, 8px padding and
// a 1px border give 38px, empty or not.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <memory>
#include <string>

namespace {

using tessera::ui::Node;

int failures = 0;

constexpr const char* kSheet = R"(
View { display: flex; flex-direction: column; align-items: flex-start; width: 100%; }
TextInput, TextArea { box-sizing: border-box; width: 200px; padding: 8px; border: 1px solid red;
    font-size: 14px; line-height: 20px; }
)";

Node& add_field(Node& parent, std::uint64_t id, const char* kind, const char* value) {
    Node& field = parent.add_child(std::make_unique<Node>(id));
    field.set_element_kind(kind);
    if (value != nullptr) {
        tessera::ui::PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = value;
        field.set_paint_data(std::move(data));
    }
    return field;
}

void expect_height(const Node& node, float height, const std::string& message) {
    if (std::abs(node.world_bounds().height - height) > 0.01F) {
        tessera::testing::err() << "FAIL: " << message << ": got " << node.world_bounds().height
                                << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    Node root(1);
    root.set_element_kind("View");
    const Node& bare = add_field(root, 2, "TextInput", nullptr);
    const Node& empty = add_field(root, 3, "TextInput", "");
    const Node& filled = add_field(root, 4, "TextInput", "abc");
    const Node& area = add_field(root, 5, "TextArea", "");

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 320.0F;
    config.height = 400.0F;
    tessera::app::AppHost host(root, tessera::ui::style::compile_stylesheet(kSheet), loop, config);
    (void)host.begin_frame(1.0 / 60.0);
    host.end_frame();

    expect_height(filled, 38.0F, "a filled field");
    expect_height(empty, 38.0F, "an empty field");
    expect_height(bare, 38.0F, "a field with no value at all");
    // One line, as a filled area is here; Chromium makes a `textarea` two rows tall (`rows`),
    // which this engine does not do.
    expect_height(area, 38.0F, "an empty text area");
    return failures == 0 ? 0 : 1;
}
