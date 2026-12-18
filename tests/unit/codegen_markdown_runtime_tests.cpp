// SPDX-License-Identifier: MIT
//
// Markdown from TSX, end to end (issue #1615): `MarkdownProbe.g.hpp` is generated at build time
// from a component with a dynamic `<Markdown source={state}>`, a static Markdown document and
// `onLink`; this test compiles that header, builds the component and drives the generated binding,
// the link callback and the dynamic source update through apply_state.

#include "MarkdownProbe.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return {};
}

const ui::Node* find_role(const ui::Node& node, std::string_view role) {
    if (node.role() == role) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_role(*child, role)) {
            return found;
        }
    }
    return nullptr;
}

std::vector<const ui::Node*> find_kind(const ui::Node& node, std::string_view kind) {
    std::vector<const ui::Node*> out;
    if (node.element_kind() == kind) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        std::vector<const ui::Node*> nested = find_kind(*child, kind);
        out.insert(out.end(), nested.begin(), nested.end());
    }
    return out;
}

std::string text_of(const ui::Node& node) {
    return node.paint_data().has_value() ? node.paint_data()->text : std::string();
}

void click(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    (void)node.run_event_bindings(event);
}

void test_generated_markdown() {
    demo::MarkdownProbe component;
    ui::Node root(960);
    component.build(root);
    component.flush_update();
    check(root.children().size() == 1, "the component builds one root view");
    if (root.children().empty()) {
        return;
    }
    ui::Node& view = *root.children().front();
    check(view.children().size() == 4, "root has two Markdown nodes, a Text and a Button");
    if (view.children().size() != 4) {
        return;
    }
    ui::Node& dynamic_markdown = *view.children()[0];
    ui::Node& static_markdown = *view.children()[1];
    ui::Node& href_text = *view.children()[2];
    ui::Node& button = *view.children()[3];

    check(dynamic_markdown.element_kind() == "Markdown" &&
              dynamic_markdown.class_name() == "tmd doc" &&
              aria(dynamic_markdown, "aria-label") == "Notes",
          "the dynamic Markdown host carries class and label");
    check(static_markdown.element_kind() == "Markdown" && static_markdown.class_name() == "tmd" &&
              aria(static_markdown, "aria-label") == "Document",
          "the static Markdown host defaults its label and class");
    check(dynamic_markdown.children().size() == 1 &&
              text_of(*dynamic_markdown.children()[0]) == "Initial doc",
          "the initial dynamic source renders its paragraph");
    check(static_markdown.children().size() == 5,
          "the static source renders heading, list, two images and a paragraph");
    const std::vector<const ui::Node*> images = find_kind(static_markdown, "Image");
    check(images.size() == 2 && images[0]->paint_data().has_value() &&
              images[0]->paint_data()->image().asset == "assets/pic.png" &&
              images[1]->paint_data().has_value() &&
              images[1]->paint_data()->image().asset == "https://example.test/i.png",
          "Markdown images use the existing Image src lowering");
    check(text_of(href_text) == "none", "the href text starts at none");

    const ui::Node* link = find_role(static_markdown, "link");
    check(link != nullptr && aria(*link, "aria-href") == "https://example.test/s",
          "the markdown link carries its destination");
    if (link != nullptr) {
        click(*const_cast<ui::Node*>(link));
        component.flush_update();
        check(text_of(href_text) == "https://example.test/s",
              "Markdown onLink reaches the generated handler with the URL");
    }

    click(button);
    component.flush_update();
    check(dynamic_markdown.children().size() == 2,
          "a changed dynamic source rerenders into its new blocks");
    if (dynamic_markdown.children().size() == 2) {
        check(dynamic_markdown.children()[0]->role() == "heading" &&
                  text_of(*dynamic_markdown.children()[1]) == "body",
              "the changed source renders a heading and a paragraph");
    }
}

} // namespace

int main() {
    test_generated_markdown();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
