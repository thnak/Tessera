// SPDX-License-Identifier: MIT
//
// ADR-165 slice 0: per-item component instances with a text field in a keyed list, compiled by the
// real front end and `tessera_codegen_cli` and driven under `tessera_testing`'s TestApp. Typing
// goes through the pointer, focus and IME paths. Each row must keep its own text, focus, caret and
// component state while rows are removed, inserted and reordered around it.

#include "RowsPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace testing = tessera::testing;
namespace ui = tessera::ui;

constexpr std::uint64_t kAppend = 3001;
constexpr std::uint64_t kInsert = 3002;
constexpr std::uint64_t kSwap = 3003;
constexpr std::uint64_t kRotate = 3004;
constexpr std::uint64_t kDropFirst = 3005;
constexpr std::uint64_t kDropLast = 3006;
constexpr std::uint64_t kList = 3010;
constexpr std::uint64_t kTitle = 3100;
constexpr std::uint64_t kInput = 3101;
constexpr std::uint64_t kMirror = 3102;
constexpr std::uint64_t kTap = 3103;
constexpr std::uint64_t kTaps = 3104;
constexpr std::uint64_t kRemove = 3105;
constexpr std::uint64_t kFormList = 3020;
constexpr std::uint64_t kFormTitle = 3200;
constexpr std::uint64_t kFormInput = 3201;
constexpr std::uint64_t kFormSave = 3202;
constexpr std::uint64_t kFormSent = 3203;
constexpr std::uint64_t kBlurFirst = 3301;
constexpr std::uint64_t kBlurSecond = 3302;
constexpr std::uint64_t kBlurSave = 3303;
constexpr std::uint64_t kBlurSent = 3304;

class RowsApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(page_);
    }

private:
    rowinstances::RowsPage page_;
};

ui::Node* descend(ui::Node& node, std::uint64_t id) {
    if (node.automation_id() == id) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = descend(*child, id); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

// The row whose `title` prop is `title`: rows are told apart by their data, never by position.
ui::Node* row(RowsApp& app, std::string_view title) {
    for (const auto& child : app.find(kList)->children()) {
        ui::Node* label = descend(*child, kTitle);
        if (label != nullptr && label->paint_data().has_value() &&
            label->paint_data()->text == title) {
            return child.get();
        }
    }
    return nullptr;
}

std::string text_in(RowsApp& app, std::string_view title, std::uint64_t id) {
    ui::Node* host = row(app, title);
    ui::Node* node = host != nullptr ? descend(*host, id) : nullptr;
    if (node == nullptr || !node->paint_data().has_value()) {
        return "<missing>";
    }
    return std::string(node->paint_data()->text);
}

std::string order(RowsApp& app) {
    std::string titles;
    for (const auto& child : app.find(kList)->children()) {
        ui::Node* label = descend(*child, kTitle);
        titles += label != nullptr && label->paint_data().has_value()
                      ? std::string(label->paint_data()->text)
                      : std::string("?");
        titles += ' ';
    }
    return titles;
}

// A pointer click on a node: the production hit test, capture, focus and click synthesis.
void click(RowsApp& app, ui::Node& node) {
    const auto bounds = node.world_bounds();
    ui::InputEvent event;
    event.x = bounds.x + bounds.width * 0.5f;
    event.y = bounds.y + bounds.height * 0.5f;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    for (const auto type : {ui::InputEventType::PointerMove, ui::InputEventType::PointerDown,
                            ui::InputEventType::PointerUp}) {
        event.type = type;
        event.timestamp_s = app.now();
        app.send(event);
    }
    (void)app.settle();
}

void click_in(RowsApp& app, std::string_view title, std::uint64_t id) {
    ui::Node* host = row(app, title);
    ui::Node* node = host != nullptr ? descend(*host, id) : nullptr;
    testing::expect(node != nullptr, "the row has the node to click");
    if (node != nullptr) {
        click(app, *node);
    }
}

void press(RowsApp& app, std::uint64_t id) {
    testing::expect(app.tap(id), "tapped a list button");
    (void)app.settle();
}

// An IME commit into whatever is focused: the normal edit path.
void type(RowsApp& app, std::string_view text) {
    ui::InputEvent event;
    event.type = ui::InputEventType::EditText;
    event.timestamp_s = app.now();
    event.text_size = static_cast<std::uint32_t>(text.size());
    std::copy_n(text.data(), text.size(), event.text.data());
    app.send(event);
    (void)app.settle();
}

void key(RowsApp& app, ui::KeyCode code) {
    ui::InputEvent event;
    event.key = code;
    for (const auto type : {ui::InputEventType::KeyDown, ui::InputEventType::KeyUp}) {
        event.type = type;
        event.timestamp_s = app.now();
        app.send(event);
    }
    (void)app.settle();
}

ui::Node* focused(RowsApp& app) {
    return app.pump().router().focus_manager().focused();
}

// The focused node is the text field of the row titled `title`.
bool focus_is_in(RowsApp& app, std::string_view title) {
    ui::Node* host = row(app, title);
    return host != nullptr && focused(app) != nullptr && focused(app) == descend(*host, kInput);
}

// The field and the component state that mirrors it both show `value`.
void expect_row(RowsApp& app, std::string_view title, std::string_view value, std::string_view taps,
                std::string_view what) {
    testing::expect_eq(text_in(app, title, kInput), std::string(value), what);
    testing::expect_eq(text_in(app, title, kMirror), std::string(value), what);
    testing::expect_eq(text_in(app, title, kTaps), std::string(taps), what);
}

void edit_rows(RowsApp& app) {
    click_in(app, "alpha", kInput);
    testing::expect(focus_is_in(app, "alpha"), "a click focuses that row's field");
    type(app, "1");
    click_in(app, "beta", kInput);
    type(app, "22");
    click_in(app, "gamma", kInput);
    type(app, "333");
    click_in(app, "beta", kTap);
    click_in(app, "beta", kTap);
    click_in(app, "gamma", kTap);
}

void test_each_row_edits_its_own_text() {
    testing::note_case("each_row_edits_its_own_text");
    RowsApp app;
    app.build();
    edit_rows(app);
    expect_row(app, "alpha", "alpha1", "0", "alpha");
    expect_row(app, "beta", "beta22", "2", "beta");
    expect_row(app, "gamma", "gamma333", "1", "gamma");
}

void test_removing_the_row_above_keeps_text_focus_caret_and_state() {
    testing::note_case("removing_the_row_above_keeps_text_focus_caret_and_state");
    RowsApp app;
    app.build();
    edit_rows(app);
    click_in(app, "beta", kInput);
    key(app, ui::key::kEnd);
    key(app, ui::key::kArrowLeft);
    press(app, kDropFirst); // a list button takes focus, as any click elsewhere does
    testing::expect_eq(order(app), std::string("beta gamma "), "alpha is gone");
    expect_row(app, "beta", "beta22", "2", "beta after removing the row above");
    expect_row(app, "gamma", "gamma333", "1", "gamma after removing the row above");
    click_in(app, "beta", kInput);
    key(app, ui::key::kEnd);
    type(app, "!");
    expect_row(app, "beta", "beta22!", "2", "the moved row still edits");
}

// Changes the list while a row's field keeps focus: the click is dispatched to the button, so no
// pointer press moves the focus off the field, as with a programmatic change (a timer, a reply).
void activate(RowsApp& app, ui::Node& button) {
    ui::Event event;
    event.type = ui::EventType::Click;
    (void)ui::dispatch_event_to(button, event);
    (void)app.settle();
}

void change(RowsApp& app, std::uint64_t id) {
    ui::Node* button = app.find(id);
    testing::expect(button != nullptr, "the list button exists");
    if (button != nullptr) {
        activate(app, *button);
    }
}

void test_focus_and_caret_follow_the_row() {
    testing::note_case("focus_and_caret_follow_the_row");
    RowsApp app;
    app.build();
    edit_rows(app);
    click_in(app, "beta", kInput);
    key(app, ui::key::kEnd);
    key(app, ui::key::kArrowLeft); // beta2|2

    change(app, kDropFirst);
    testing::expect(focus_is_in(app, "beta"), "focus stays when the row above is removed");
    type(app, "a");
    expect_row(app, "beta", "beta2a2", "2", "the caret stayed where it was");

    change(app, kInsert);
    testing::expect_eq(order(app), std::string("beta new gamma "), "inserted below beta");
    testing::expect(focus_is_in(app, "beta"), "focus stays through an insert");
    type(app, "b");
    expect_row(app, "beta", "beta2ab2", "2", "caret after an insert");

    change(app, kSwap);
    testing::expect_eq(order(app), std::string("gamma new beta "), "ends swapped");
    testing::expect(focus_is_in(app, "beta"), "focus follows the row through a reorder");
    type(app, "c");
    expect_row(app, "beta", "beta2abc2", "2", "caret after a reorder");
    expect_row(app, "gamma", "gamma333", "1", "gamma after a reorder");
    expect_row(app, "new", "new", "0", "the inserted row is fresh");

    change(app, kRotate);
    testing::expect_eq(order(app), std::string("new beta gamma "), "rotated");
    testing::expect(focus_is_in(app, "beta"), "focus follows the row through a rotate");
    type(app, "d");
    expect_row(app, "beta", "beta2abcd2", "2", "caret after a rotate");
}

void test_removing_the_focused_row_drops_focus() {
    testing::note_case("removing_the_focused_row_drops_focus");
    RowsApp app;
    app.build();
    edit_rows(app);
    click_in(app, "gamma", kInput);
    change(app, kDropLast);
    testing::expect_eq(order(app), std::string("alpha beta "), "gamma is gone");
    type(app, "z");
    expect_row(app, "alpha", "alpha1", "0", "typing after the focused row left edits nothing");
    expect_row(app, "beta", "beta22", "2", "typing after the focused row left edits nothing");
    change(app, kAppend);
    expect_row(app, "new", "new", "0", "a new row does not inherit a removed row's state");
}

void test_a_row_removes_itself() {
    testing::note_case("a_row_removes_itself");
    RowsApp app;
    app.build();
    edit_rows(app);
    click_in(app, "beta", kRemove);
    testing::expect_eq(order(app), std::string("alpha gamma "), "beta removed itself");
    expect_row(app, "alpha", "alpha1", "0", "alpha");
    expect_row(app, "gamma", "gamma333", "1", "gamma");
}

// The row titled `title` of the list of rows that own a `Form`.
ui::Node* form_row(RowsApp& app, std::string_view title) {
    for (const auto& child : app.find(kFormList)->children()) {
        ui::Node* label = descend(*child, kFormTitle);
        if (label != nullptr && label->paint_data().has_value() &&
            label->paint_data()->text == title) {
            return child.get();
        }
    }
    return nullptr;
}

ui::Node& form_node(RowsApp& app, std::string_view title, std::uint64_t id) {
    ui::Node* host = form_row(app, title);
    ui::Node* node = host != nullptr ? descend(*host, id) : nullptr;
    testing::expect(node != nullptr, "the form row has the node");
    return node != nullptr ? *node : app.root();
}

std::string form_text(RowsApp& app, std::string_view title, std::uint64_t id) {
    const ui::Node& node = form_node(app, title, id);
    return node.paint_data().has_value() ? std::string(node.paint_data()->text) : "<missing>";
}

// Every painted string of the row, which includes the error line its `Field` renders.
std::string painted(const ui::Node& node) {
    std::string all;
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        all += std::string(node.paint_data()->text) + "|";
    }
    for (const auto& child : node.children()) {
        all += painted(*child);
    }
    return all;
}

void test_each_row_form_follows_its_row() {
    testing::note_case("each_row_form_follows_its_row");
    RowsApp app;
    app.build();
    const std::string pristine = painted(*form_row(app, "alpha"));
    click(app, form_node(app, "beta", kFormInput));
    key(app, ui::key::kEnd);
    type(app, "7");
    testing::expect_eq(form_text(app, "beta", kFormInput), std::string("seed7"), "beta typed");
    testing::expect_eq(form_text(app, "alpha", kFormInput), std::string("seed"), "alpha untouched");

    // Empty gamma's field: its own Required rule, its own error line.
    click(app, form_node(app, "gamma", kFormInput));
    key(app, ui::key::kEnd);
    for (int i = 0; i < 4; ++i) {
        key(app, ui::key::kBackspace);
    }
    testing::expect_eq(form_text(app, "gamma", kFormInput), std::string(), "gamma emptied");
    const std::string invalid = painted(*form_row(app, "gamma"));
    testing::expect(invalid.find("Required|") != std::string::npos, "gamma shows its error line");
    testing::expect_eq(painted(*form_row(app, "alpha")), pristine, "alpha shows no error");
    activate(app, form_node(app, "gamma", kFormSave));
    testing::expect_eq(form_text(app, "gamma", kFormSent), std::string("sent 0"),
                       "an invalid row does not submit");
    click(app, form_node(app, "beta", kFormSave));
    testing::expect_eq(form_text(app, "beta", kFormSent), std::string("sent 1"), "beta submits");

    click(app, form_node(app, "beta", kFormInput));
    key(app, ui::key::kEnd);
    change(app, kDropFirst);
    change(app, kSwap);
    testing::expect(focused(app) == &form_node(app, "beta", kFormInput),
                    "focus follows the row form");
    type(app, "8");
    testing::expect_eq(form_text(app, "beta", kFormInput), std::string("seed78"),
                       "beta's controller and editor moved with it");
    testing::expect_eq(form_text(app, "beta", kFormSent), std::string("sent 1"), "beta's state");
    testing::expect_eq(form_text(app, "gamma", kFormInput), std::string(), "gamma stays empty");
    testing::expect_eq(painted(*form_row(app, "gamma")), invalid, "gamma keeps its error");
}

// A submit validates every field, touched or not: the offending ones show their errors and the
// first takes focus, without the app ever calling `set_form_focus`.
void test_submit_validates_untouched_fields() {
    testing::note_case("submit_validates_untouched_fields");
    RowsApp app;
    app.build();
    const auto sent = [&] { return std::string(app.find(kBlurSent)->paint_data()->text); };
    click(app, *app.find(kBlurSave));
    testing::expect_eq(sent(), std::string("sent 0"), "an empty required field refuses a submit");
    testing::expect(focused(app) == app.find(kBlurFirst), "the first invalid field takes focus");
    testing::expect(painted(app.root()).find("Required|") != std::string::npos,
                    "the untouched field shows its error");
    testing::expect_eq(std::string(app.find(kBlurSecond)->paint_data()->text), std::string("two"),
                       "the object literal `initial` seeds the field");
    type(app, "a");
    click(app, *app.find(kBlurSave));
    testing::expect_eq(sent(), std::string("sent 1"), "the never-focused field does not block");
}

void test_enter_submits_the_focused_field() {
    testing::note_case("enter_submits_the_focused_field");
    RowsApp app;
    app.build();
    click(app, *app.find(kBlurFirst));
    type(app, "a");
    key(app, ui::key::kEnter);
    testing::expect_eq(std::string(app.find(kBlurSent)->paint_data()->text), std::string("sent 1"),
                       "Enter submits the form");
}

} // namespace

int main() {
    test_submit_validates_untouched_fields();
    test_enter_submits_the_focused_field();
    test_each_row_form_follows_its_row();
    test_each_row_edits_its_own_text();
    test_removing_the_row_above_keeps_text_focus_caret_and_state();
    test_focus_and_caret_follow_the_row();
    test_removing_the_focused_row_drops_focus();
    test_a_row_removes_itself();
    if (testing::failures() != 0) {
        testing::err() << testing::failures() << " failure(s)\n";
        return 1;
    }
    testing::out() << "row_instances: ok\n";
    return 0;
}
