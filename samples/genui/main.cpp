// SPDX-License-Identifier: MIT
//
// The generative-UI sandbox from a host's side (ADR-122, issue #1566): a source text the model
// wrote is compiled and evaluated in process, mounted under a scene node, and its `onAction` call
// reaches this program. No C++ is generated. The sample is GPU-free so it builds on every lane;
// a real app mounts the same `GenUi` under its window root and lets the app's input router deliver
// the click.

#include "tessera/genui/component.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace genui = tessera::genui;
namespace ui = tessera::ui;

constexpr std::string_view kSource = R"tsx(import { Card } from "tessera-ui/Card";
import { Button } from "tessera-ui/Button";
export function App() {
  return (
    <Card title="Weekly summary">
      <Button label="Send report" onPress={() => onAction("send", 7)}>
        <Text>Send report</Text>
      </Button>
    </Card>
  );
}
)tsx";

void collect(const ui::Node& node, std::string& out) {
    if (const auto& paint = node.paint_data(); paint && !paint->text.empty()) {
        out += (out.empty() ? "" : "|") + paint->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

ui::Node* find_role(ui::Node& node, std::string_view role) {
    if (node.role() == role) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_role(*child, role)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    genui::GenUi::Options options;
    options.label = "Generated summary";
    options.on_action = [](std::string_view name, const tessera::compiler::eval::Value& payload) {
        std::cout << "onAction: " << name;
        if (const std::int32_t* number = payload.as_int()) {
            std::cout << " " << *number;
        }
        std::cout << "\n";
    };
    genui::GenUi component(options);
    ui::Node root(1);
    component.build(root);
    if (!component.set_source(kSource)) {
        const auto& error = component.last_error();
        std::cerr << "genui_sample: " << (error ? error->code + ": " + error->detail : "failed")
                  << "\n";
        return 1;
    }

    std::string text;
    collect(root, text);
    std::cout << "scene: " << text << "\n";

    if (ui::Node* button = find_role(root, "button")) {
        (void)component.press(button->automation_id());
    }
    std::cout << "revision: " << component.revision() << "\n";
    return 0;
}
