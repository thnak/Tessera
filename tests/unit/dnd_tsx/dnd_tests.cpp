// SPDX-License-Identifier: MIT
//
// The drag-and-drop sample (samples/drag-and-drop) compiled from TSX and driven end to end: a
// keyed list reorders by pointer and by keyboard, and a card moves between two columns.

#include "CardBoard.hpp"
#include "SortList.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"

#include <fstream>
#include <sstream>
#include <string>

namespace {

namespace testing = tessera::testing;
namespace ui = tessera::ui;

std::string stylesheet() {
    std::ifstream file(TESSERA_DND_CSS);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

template<class Component> class App final : public testing::TestApp {
public:
    App()
        : TestApp(make_config()) {}

    void build_scene() override {
        mount(component_);
    }

    // The samples' status line is the only text with a space in it.
    [[nodiscard]] std::string summary() {
        const std::string* text = find_summary(root());
        return text == nullptr ? "<absent>" : *text;
    }
    // The node whose first text child reads `label`.
    [[nodiscard]] ui::Node* item(std::string_view label) {
        return find_item(root(), label);
    }

    void drag(ui::Node& from, ui::Node& to) {
        const auto a = from.world_bounds();
        const auto b = to.world_bounds();
        pointer(ui::InputEventType::PointerDown, a.x + a.width / 2, a.y + a.height / 2);
        pointer(ui::InputEventType::PointerMove, b.x + b.width / 2, b.y + b.height / 2);
        pointer(ui::InputEventType::PointerUp, b.x + b.width / 2, b.y + b.height / 2);
        settle();
    }
    // Presses `from` and moves over `to` without releasing; `release` cancels the drag.
    void hold(ui::Node& from, ui::Node& to) {
        const auto a = from.world_bounds();
        const auto b = to.world_bounds();
        pointer(ui::InputEventType::PointerDown, a.x + a.width / 2, a.y + a.height / 2);
        pointer(ui::InputEventType::PointerMove, b.x + b.width / 2, b.y + b.height / 2);
        settle();
    }
    void release() {
        pointer(ui::InputEventType::PointerCancel, 0, 0);
        settle();
    }
    void click(ui::Node& node) {
        const auto box = node.world_bounds();
        pointer(ui::InputEventType::PointerDown, box.x + box.width / 2, box.y + box.height / 2);
        pointer(ui::InputEventType::PointerUp, box.x + box.width / 2, box.y + box.height / 2);
        settle();
    }
    void key(std::uint32_t code) {
        ui::InputEvent event;
        event.key = code;
        event.type = ui::InputEventType::KeyDown;
        send(event);
        event.type = ui::InputEventType::KeyUp;
        send(event);
        settle();
    }

private:
    static Config make_config() {
        Config config;
        config.stylesheet = stylesheet();
        return config;
    }
    void pointer(ui::InputEventType type, float x, float y) {
        ui::InputEvent event;
        event.type = type;
        event.x = x;
        event.y = y;
        event.pointer_id = 1;
        event.button = ui::PointerButton::Left;
        event.is_primary = true;
        send(event);
    }
    static ui::Node* find_item(ui::Node& node, std::string_view label) {
        for (const auto& child : node.children()) {
            const auto& paint = child->paint_data();
            if (paint.has_value() && paint->text == label) {
                return &node;
            }
        }
        for (const auto& child : node.children()) {
            if (ui::Node* found = find_item(*child, label)) {
                return found;
            }
        }
        return nullptr;
    }

    static const std::string* find_summary(ui::Node& node) {
        const auto& paint = node.paint_data();
        if (paint.has_value() && paint->text.find(' ') != std::string::npos) {
            return &paint->text;
        }
        for (const auto& child : node.children()) {
            if (const std::string* found = find_summary(*child)) {
                return found;
            }
        }
        return nullptr;
    }

    Component component_;
};

void test_sortable_list() {
    testing::note_case("sortable_list");
    App<dndtsx::SortList> app;
    app.build();
    app.settle();
    testing::expect_eq(app.summary(), std::string("alpha bravo charlie delta "), "initial order");

    ui::Node* alpha = app.item("alpha");
    ui::Node* charlie = app.item("charlie");
    testing::expect(alpha != nullptr && charlie != nullptr, "the rows exist");
    app.hold(*alpha, *charlie);
    testing::expect(alpha->class_name() == "row dragging", "the lifted row re-renders");
    testing::expect(charlie->class_name() == "row over", "and so does the row under the pointer");
    app.release();
    testing::expect(alpha->class_name() == "row" && charlie->class_name() == "row",
                    "a cancel restores both");

    app.drag(*alpha, *charlie);
    testing::expect_eq(app.summary(), std::string("bravo charlie alpha delta "),
                       "a row dragged down lands at the target's place");
    testing::expect(app.item("alpha") == alpha, "the keyed row kept its node");

    app.drag(*app.item("delta"), *app.item("bravo"));
    testing::expect_eq(app.summary(), std::string("delta bravo charlie alpha "),
                       "and dragged up, after the list was reordered once");

    app.click(*app.item("delta")); // a press focuses the source
    app.key(ui::key::kSpace);
    app.key(ui::key::kArrowDown);
    app.key(ui::key::kArrowDown);
    app.key(ui::key::kSpace);
    testing::expect_eq(app.summary(), std::string("bravo charlie delta alpha "),
                       "Space, two arrows and Space reorder by keyboard");
}

void test_two_columns() {
    testing::note_case("two_column_board");
    App<dndtsx::CardBoard> app;
    app.build();
    app.settle();
    testing::expect_eq(app.summary(), std::string("write review | plan | none"), "initial board");

    ui::Node* plan = app.item("plan");
    testing::expect(plan != nullptr && plan->parent() != nullptr, "the done column has a card");
    app.drag(*app.item("write"), *plan->parent());
    testing::expect_eq(app.summary(), std::string("review | plan write | moved write"),
                       "the card moved to the other column and heard about it");

    app.drag(*app.item("review"), *app.item("review")->parent());
    testing::expect_eq(app.summary(), std::string("review | plan write | moved review"),
                       "a drop on its own column is taken and changes nothing");

    app.drag(*app.item("plan"), *app.item("review")->parent());
    testing::expect_eq(app.summary(), std::string("review plan | write | moved plan"),
                       "and back again");
}

} // namespace

int main() {
    test_sortable_list();
    test_two_columns();
    return testing::failures() == 0 ? 0 : 1;
}
