// SPDX-License-Identifier: MIT
//
// AppHost's default text context menu (issue #1327) through a real AppHost: a surviving
// `InputDispatchResult` opens the menu at the result's point, Copy/Paste round-trip through the
// window clipboard when the menu's own rows are activated, a `user-select: none` subtree and a
// secure field suppress or trim it, and a keyboard request anchors at the node centre.
// Deterministic: the host runs on a ManualClock and every request carries its own point; no fonts
// are needed because the field sizing is explicit inline style, not measured text.
//
// AppHost exposes no accessor for its internal DefaultContextMenu, so the model assertions call
// `build_context_menu` with the same target/clipboard/point the host opened with (the host's
// `open` is a thin wrapper over that factory), and the activation assertions click the rows the
// host actually mounted (their `automation_id` is the command ordinal), which is the user path.

#include "tessera/app/host.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_types.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/text/context_menu_model.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/edit_keymap.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

namespace ui = tessera::ui;
namespace text = tessera::ui::text;
namespace hal = tessera::hal;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.5f;
}

void check_near(float actual, float expected, const char* message) {
    if (!near(actual, expected)) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

bool model_item_enabled(const text::ContextMenuModel& model, text::EditCommand command) {
    const text::ContextMenuItem* item = model.find(command);
    return item != nullptr && item->enabled;
}

void find_row_rec(ui::Node& node, text::EditCommand command, ui::Node*& found) {
    if (found != nullptr) {
        return;
    }
    if (node.automation_id() == static_cast<std::uint64_t>(command) && node.role() == "menuitem") {
        found = &node;
        return;
    }
    for (const auto& child : node.children()) {
        find_row_rec(*child, command, found);
    }
}

// Clicks the mounted row for `command` through the public scene dispatch, exactly as a pointer
// activation would. Rows carry their command ordinal as automation id (see host_context_menu.cpp).
bool click_row(ui::Node& root, text::EditCommand command) {
    ui::Node* row = nullptr;
    find_row_rec(root, command, row);
    if (row == nullptr) {
        return false;
    }
    ui::Event event;
    event.type = ui::EventType::Click;
    event.x = 0.0f;
    event.y = 0.0f;
    return ui::dispatch_event_to(*row, event);
}

// One headless window: a root with a single text field at {20,30,200,40}, the
// field's controller/runtime, and an AppHost over all of it. The clipboard is lent to the host;
// the fixture owns it so the borrowed pointer outlives the menu exactly as the header requires.
struct FieldFixture {
    FieldFixture(std::string_view initial_text, bool secure = false)
        : controller(),
          runtime(controller) {
        root.set_element_kind("View");

        auto field_owner = std::make_unique<ui::Node>(2);
        field = field_owner.get();
        field->set_element_kind("TextInput");
        field->set_focusable(true);
        field->set_tab_index(0);
        field->set_inline_style_text("width", "200px");
        field->set_inline_style_text("height", "40px");
        field->set_inline_style_text("margin-left", "20px");
        field->set_inline_style_text("margin-top", "30px");
        root.add_child(std::move(field_owner));

        runtime.attach(field);
        controller.set_text(initial_text);
        if (secure) {
            controller.set_secure(true);
        }

        host = std::make_unique<tessera::app::AppHost>(root, ui::style::compile_stylesheet(""),
                                                       loop, config());
        host->set_clipboard(&clipboard);

        frame();
    }

    ~FieldFixture() {
        host.reset();
        runtime.detach();
    }

    void frame() {
        (void)host->begin_frame(1.0 / 60.0);
        host->end_frame();
    }

    static tessera::app::HostConfig config() {
        tessera::app::HostConfig value;
        value.width = 400.0f;
        value.height = 300.0f;
        return value;
    }

    // A surviving pointer request at (x, y) on the field, the shape the pump/router leave behind.
    ui::InputDispatchResult pointer_request(float x, float y) const {
        ui::InputDispatchResult result;
        result.context_menu_requested = true;
        result.context_menu_target = field;
        result.context_menu_x = x;
        result.context_menu_y = y;
        result.context_menu_keyboard = false;
        return result;
    }

    // A surviving keyboard request: the dispatcher already put the node centre in the point.
    ui::InputDispatchResult keyboard_request() const {
        ui::InputDispatchResult result;
        result.context_menu_requested = true;
        result.context_menu_target = field;
        result.context_menu_keyboard = true;
        const tessera::rendering::rhi::Rect bounds = field->world_bounds();
        result.context_menu_x = bounds.x + bounds.width / 2.0f;
        result.context_menu_y = bounds.y + bounds.height / 2.0f;
        return result;
    }

    // The model the host's open() built for this request (its factory, same inputs).
    [[nodiscard]] bool model_for(const ui::InputDispatchResult& result,
                                 text::ContextMenuModel& out) {
        return text::build_context_menu(*field, &clipboard, result.context_menu_x,
                                        result.context_menu_y, result.context_menu_keyboard, out);
    }

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    ui::Node root{1};
    ui::Node* field = nullptr;
    text::EditController controller;
    text::TextInputRuntime runtime;
    hal::MemoryClipboard clipboard;
    std::unique_ptr<tessera::app::AppHost> host;
};

// 1. A selection plus a non-empty clipboard opens the menu with Copy and Paste enabled, anchored
//    at the request point.
void menu_opens_with_copy_and_paste_enabled() {
    FieldFixture f("hello world");
    f.controller.buffer().set_selection(0, 5); // "hello"
    const auto written = f.clipboard.write_text("clip text");
    check(written.has_value(), "the clipboard write lands");

    const ui::InputDispatchResult request = f.pointer_request(45.0f, 40.0f);
    text::ContextMenuModel model;
    check(f.model_for(request, model), "the factory builds a model for this request");
    check_near(model.x, 45.0f, "the model anchors at the request x");
    check_near(model.y, 40.0f, "the model anchors at the request y");
    check(!model.keyboard, "a pointer request is not a keyboard request");
    const text::ContextMenuItem* copy = model.find(text::EditCommand::Copy);
    check(copy != nullptr && copy->enabled && copy->id == "copy",
          "Copy is enabled for a non-empty selection");
    const text::ContextMenuItem* paste = model.find(text::EditCommand::Paste);
    check(paste != nullptr && paste->enabled && paste->id == "paste",
          "Paste is enabled for a non-empty clipboard");
    check(model_item_enabled(model, text::EditCommand::Cut),
          "Cut follows Copy on an editable field");

    check(f.host->handle_context_menu_request(request), "a surviving request opens the menu");
    // The entry is `Pending` until the next begin_frame flush mounts it; is_open() is the flush
    // outcome, which is also what a real driver sees on its next tick.
    f.frame();
    check(f.host->context_menu_open(), "the host reports the menu open");
    check(f.host->overlays().size() == 1, "exactly one overlay entry opened");

    f.host->close_context_menu();
    check(!f.host->context_menu_open(), "close_context_menu closes the entry");
}

// 2. Activation round-trip through the mounted rows: Copy puts the selection on the clipboard,
//    Paste replaces it.
void activation_copy_then_paste_round_trips() {
    FieldFixture f("hello world");
    f.controller.buffer().set_selection(0, 5); // "hello"

    check(f.host->handle_context_menu_request(f.pointer_request(45.0f, 40.0f)),
          "the first request opens the menu");
    f.frame(); // mount the entry (see menu_opens_with_copy_and_paste_enabled)
    check(f.host->context_menu_open(), "the first menu is mounted");
    check(click_row(f.root, text::EditCommand::Copy), "the Copy row dispatches its click");
    check(!f.host->context_menu_open(), "activation closes the menu");
    check(f.clipboard.text() == "hello", "Copy put the selection on the clipboard");

    // Paste replaces the still-selected "hello" with a fresh clipboard payload.
    const auto written = f.clipboard.write_text("goodbye");
    check(written.has_value(), "the clipboard write lands");
    f.controller.buffer().set_selection(0, 5);
    check(f.host->handle_context_menu_request(f.pointer_request(45.0f, 40.0f)),
          "a new request reopens the menu");
    f.frame();
    check(f.host->context_menu_open(), "the second menu is mounted");
    check(click_row(f.root, text::EditCommand::Paste), "the Paste row dispatches its click");
    check(std::string_view(f.controller.buffer().text()) == "goodbye world",
          "Paste replaced the selection");
    check(f.clipboard.text() == "goodbye", "Paste leaves the clipboard untouched");
    check(!f.host->context_menu_open(), "the Paste activation closes the menu");
}

// 3a. `user-select: none` on an ancestor does not suppress the menu for an editable field:
// the field stays selectable regardless (text-editing-v1 section 6; interaction_style_tests
// pins Node::text_selection_allowed the same way), so its menu opens normally. A target
// without a text runtime is the suppression case the model actually has.
void user_select_none_keeps_the_field_menu() {
    FieldFixture f("hello world");
    f.controller.buffer().set_selection(0, 5);
    (void)f.clipboard.write_text("clip text");
    f.root.set_user_select(ui::UserSelect::None);
    check(f.field->text_selection_allowed(),
          "an editable field stays selectable under a user-select:none ancestor");

    check(f.host->handle_context_menu_request(f.pointer_request(45.0f, 40.0f)),
          "a user-select:none ancestor does not suppress the field's menu");
    f.frame();
    check(f.host->context_menu_open(), "the menu opened for the field");
    f.host->close_context_menu();
    check(f.host->overlays().size() == 0, "the closed menu left no entry behind");
}

// 3a2. A request whose target carries no text runtime builds no model and opens nothing.
void target_without_runtime_opens_nothing() {
    FieldFixture f("hello world");
    f.controller.buffer().set_selection(0, 5);
    (void)f.clipboard.write_text("clip text");

    ui::InputDispatchResult bare;
    bare.context_menu_requested = true;
    bare.context_menu_target = &f.root; // a plain View: no TextInputRuntime attached
    bare.context_menu_x = 45.0f;
    bare.context_menu_y = 40.0f;
    check(!f.host->handle_context_menu_request(bare),
          "a target with no text runtime opens nothing");
    check(!f.host->context_menu_open(), "nothing is open after the refused request");
    check(f.host->overlays().size() == 0, "no overlay entry was created");
}

// 3b. A secure field never offers Copy/Cut, even with a selection; the menu still opens on
//     Paste/SelectAll when those items are enabled.
void secure_field_disables_copy_and_cut() {
    FieldFixture f("hunter2", true);
    f.controller.buffer().set_selection(0, 7); // everything
    (void)f.clipboard.write_text("clip text");

    text::ContextMenuModel model;
    check(f.model_for(f.pointer_request(45.0f, 40.0f), model),
          "the secure field still builds a model");
    const text::ContextMenuItem* copy = model.find(text::EditCommand::Copy);
    const text::ContextMenuItem* cut = model.find(text::EditCommand::Cut);
    check(copy != nullptr && !copy->enabled, "Copy is disabled in a secure field");
    check(cut != nullptr && !cut->enabled, "Cut is disabled in a secure field");
    check(model_item_enabled(model, text::EditCommand::Paste),
          "Paste stays enabled in a secure field");

    check(f.host->handle_context_menu_request(f.pointer_request(45.0f, 40.0f)),
          "the secure field's menu still opens on its other items");
    f.frame();
    check(f.host->context_menu_open(), "the host reports the secure menu open");

    // A disabled row never runs and never closes (the library Menu's rule).
    check(click_row(f.root, text::EditCommand::Copy), "the disabled Copy row still dispatches");
    check(f.host->context_menu_open(), "a disabled row leaves the menu open");
    check(f.clipboard.text() == "clip text", "the secure Copy left the clipboard alone");
    check(std::string_view(f.controller.buffer().text()) == "hunter2",
          "the secure Copy left the buffer alone");
    f.host->close_context_menu();
}

// 3c. A result that does not request a menu answers false and opens nothing; so does a request
//     naming no target.
void unrequested_result_opens_nothing() {
    FieldFixture f("hello world");
    f.controller.buffer().select_all();

    {
        ui::InputDispatchResult result;
        result.context_menu_requested = false;
        check(!f.host->handle_context_menu_request(result), "a non-request result is refused");
        check(!f.host->context_menu_open(), "nothing opened for the non-request");
    }
    {
        ui::InputDispatchResult result;
        result.context_menu_requested = true;
        result.context_menu_target = nullptr;
        result.context_menu_x = 10.0f;
        result.context_menu_y = 10.0f;
        check(!f.host->handle_context_menu_request(result), "a targetless request is refused");
        check(!f.host->context_menu_open(), "nothing opened for the targetless request");
    }
    check(f.host->overlays().size() == 0, "neither refused request created an entry");
}

// 4. A keyboard request opens the menu anchored at the node's world-bounds centre.
void keyboard_request_anchors_at_the_centre() {
    FieldFixture f("hello world");
    f.controller.buffer().set_selection(0, 5);
    (void)f.clipboard.write_text("clip text");

    const ui::InputDispatchResult result = f.keyboard_request();
    check(result.context_menu_keyboard, "the fixture marks the request as keyboard");
    const tessera::rendering::rhi::Rect bounds = f.field->world_bounds();
    check(bounds.width > 0.0f && bounds.height > 0.0f, "the field was laid out before the ask");

    text::ContextMenuModel model;
    check(f.model_for(result, model), "the keyboard request builds a model");
    check(model.keyboard, "the model records the keyboard path");
    check_near(model.x, bounds.x + bounds.width / 2.0f,
               "the keyboard menu anchors at the centre x");
    check_near(model.y, bounds.y + bounds.height / 2.0f,
               "the keyboard menu anchors at the centre y");
    check(model_item_enabled(model, text::EditCommand::Copy),
          "Copy is enabled on the keyboard menu too");

    check(f.host->handle_context_menu_request(result), "a keyboard request opens the menu");
    f.frame();
    check(f.host->context_menu_open(), "the host reports the keyboard menu open");

    f.host->close_context_menu();
    check(!f.host->context_menu_open(), "the keyboard menu closes");
}

} // namespace

int main() {
    menu_opens_with_copy_and_paste_enabled();
    activation_copy_then_paste_round_trips();
    user_select_none_keeps_the_field_menu();
    target_without_runtime_opens_nothing();
    secure_field_disables_copy_and_cut();
    unrequested_result_opens_nothing();
    keyboard_request_anchors_at_the_centre();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "host_context_menu: ok\n";
    return 0;
}
