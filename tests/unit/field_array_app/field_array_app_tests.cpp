// SPDX-License-Identifier: MIT
//
// ADR-165: the field-array example compiled by the real front end and `tessera_codegen_cli` and
// driven through the pointer, focus and IME paths. Rows are read in document order; each keeps its
// own text while rows are removed and inserted around it.

#include "AccountsPage.hpp"
#include "FriendsPage.hpp"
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
#include <vector>

namespace {

namespace testing = tessera::testing;
namespace ui = tessera::ui;

constexpr std::uint64_t kList = 4000;
constexpr std::uint64_t kAdd = 4001;
constexpr std::uint64_t kSubmit = 4002;
constexpr std::uint64_t kSent = 4003;
constexpr std::uint64_t kInput = 4101;
constexpr std::uint64_t kRemove = 4102;
constexpr std::uint64_t kInsert = 4103;

class FriendsApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(page_);
    }

private:
    fieldarray::FriendsPage page_;
};

void collect(ui::Node& node, std::uint64_t id, std::vector<ui::Node*>& out) {
    if (node.automation_id() == id) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect(*child, id, out);
    }
}

std::vector<ui::Node*> all(FriendsApp& app, std::uint64_t id) {
    std::vector<ui::Node*> out;
    collect(*app.find(kList), id, out);
    return out;
}

// The text of a node and its descendants, which is how a text input paints its value.
std::string text_of(const ui::Node& node) {
    std::string out;
    if (node.paint_data().has_value()) {
        out = std::string(node.paint_data()->text);
    }
    for (const auto& child : node.children()) {
        out += text_of(*child);
    }
    return out;
}

std::string values(FriendsApp& app) {
    std::string out;
    for (ui::Node* input : all(app, kInput)) {
        out += text_of(*input);
        out += '|';
    }
    return out;
}

// A pointer click on a node: the production hit test, capture, focus and click synthesis.
void click(testing::TestApp& app, ui::Node& node) {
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

void click_nth(FriendsApp& app, std::uint64_t id, std::size_t index) {
    const std::vector<ui::Node*> found = all(app, id);
    testing::expect(index < found.size(), "the row has the node to click");
    if (index < found.size()) {
        click(app, *found[index]);
    }
}

void press(testing::TestApp& app, std::uint64_t id) {
    testing::expect(app.tap(id), "tapped a button");
    (void)app.settle();
}

// An IME commit into whatever is focused: the normal edit path.
void type(FriendsApp& app, std::string_view text) {
    ui::InputEvent event;
    event.type = ui::InputEventType::EditText;
    event.timestamp_s = app.now();
    event.text_size = static_cast<std::uint32_t>(text.size());
    std::copy_n(text.data(), text.size(), event.text.data());
    app.send(event);
    (void)app.settle();
}

std::string sent(FriendsApp& app) {
    return text_of(*app.find(kSent));
}

void seeds_one_row_per_initial_value() {
    FriendsApp app;
    app.build();
    testing::expect(values(app) == "jared|ian|brent|", "rows seeded from initial");
    testing::expect(all(app, kAdd).empty(), "no add button while there are rows");
}

void editing_stays_with_its_row() {
    FriendsApp app;
    app.build();
    click_nth(app, kInput, 1);
    type(app, "!");
    testing::expect(values(app) == "jared|ian!|brent|", "typed into the second row");
    click_nth(app, kRemove, 0);
    testing::expect(values(app) == "ian!|brent|", "removing the first row keeps the others");
    click_nth(app, kInsert, 1);
    testing::expect(values(app) == "ian!||brent|", "inserted an empty row");
}

void appends_when_empty() {
    FriendsApp app;
    app.build();
    for (int i = 0; i < 3; ++i) {
        click_nth(app, kRemove, 0);
    }
    testing::expect(values(app).empty(), "all rows removed");
    press(app, kAdd);
    testing::expect(values(app) == "|", "one empty row appended");
    testing::expect(all(app, kAdd).empty(), "the add button left");
}

void submit_validates_rows_and_focuses_the_first_bad_one() {
    FriendsApp app;
    app.build();
    click_nth(app, kInsert, 2);
    press(app, kSubmit);
    testing::expect(sent(app) == "sent 0", "an empty required row blocks the submit");
    const std::vector<ui::Node*> inputs = all(app, kInput);
    testing::expect(inputs.size() == 4, "four rows");
    type(app, "zed");
    testing::expect(values(app) == "jared|ian|zed|brent|", "the empty row had the focus");
    press(app, kSubmit);
    testing::expect(sent(app) == "sent 1", "every row valid submits");
    testing::expect(text_of(*app.find(4004)) == "jared,ian,zed,brent,",
                    "the handler gets the values in row order");
}

void key(FriendsApp& app, ui::KeyCode code) {
    ui::InputEvent event;
    event.key = code;
    event.timestamp_s = app.now();
    for (const auto type : {ui::InputEventType::KeyDown, ui::InputEventType::KeyUp}) {
        event.type = type;
        app.send(event);
    }
    (void)app.settle();
}

void enter_in_a_row_submits_the_form() {
    FriendsApp app;
    app.build();
    click_nth(app, kInput, 2);
    key(app, ui::key::kEnter);
    testing::expect(sent(app) == "sent 1", "Enter in a row submits the owner's form");
}

void a_failed_submit_shows_the_error_on_the_row() {
    FriendsApp app;
    app.build();
    click_nth(app, kInsert, 0);
    testing::expect(text_of(*app.find(kList)).find("required") == std::string::npos &&
                        text_of(*app.find(kList)).find("Required") == std::string::npos,
                    "a pristine row shows no error");
    press(app, kSubmit);
    testing::expect(text_of(*app.find(kList)).find("equired") != std::string::npos,
                    "the empty row shows its error");
}

class AccountsApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(page_);
    }

private:
    fieldarray::AccountsPage page_;
};

std::vector<ui::Node*> accounts(AccountsApp& app, std::uint64_t id) {
    std::vector<ui::Node*> out;
    collect(*app.find(5000), id, out);
    return out;
}

std::string users(AccountsApp& app) {
    std::string out;
    for (ui::Node* input : accounts(app, 5101)) {
        out += text_of(*input);
        out += '|';
    }
    return out;
}

void records_seed_their_columns_and_hide_the_secret_one() {
    AccountsApp app;
    app.build();
    testing::expect(users(app) == "ann|bo|", "the user column is seeded");
    const std::string tree = text_of(*app.find(5000));
    testing::expect(tree.find("hunter2") == std::string::npos,
                    "a secret seed is nowhere in the tree");
    press(app, 5001);
    testing::expect(users(app) == "ann|bo|new|", "append takes a record in any key order");
    testing::expect(text_of(*app.find(5000)).find("pnew") == std::string::npos,
                    "the appended secret stays out of the tree");
}

void reset_restores_the_seeded_rows() {
    AccountsApp app;
    app.build();
    const std::vector<ui::Node*> remove = accounts(app, 5103);
    testing::expect(remove.size() == 2, "two rows");
    click(app, *remove.front());
    press(app, 5001);
    testing::expect(users(app) == "bo|new|", "one removed, one appended");
    press(app, 5004);
    testing::expect(users(app) == "ann|bo|", "reset returns the seeded rows");
}

void a_required_secret_blocks_the_submit() {
    AccountsApp app;
    app.build();
    press(app, 5002);
    testing::expect(text_of(*app.find(5003)) == "sent 0", "the empty secret blocks the submit");
}

void a_submit_hands_over_the_records() {
    AccountsApp app;
    app.build();
    const std::vector<ui::Node*> inputs = accounts(app, 5102);
    testing::expect(inputs.size() == 2, "two secrets");
    click(app, *inputs.back());
    ui::InputEvent event;
    event.type = ui::InputEventType::EditText;
    event.timestamp_s = app.now();
    event.text_size = 1;
    event.text[0] = 'x';
    app.send(event);
    (void)app.settle();
    press(app, 5002);
    testing::expect(text_of(*app.find(5005)) == "ann:hunter2,bo:x,",
                    "the handler gets records, secrets included");
}

} // namespace

int main() {
    seeds_one_row_per_initial_value();
    editing_stays_with_its_row();
    appends_when_empty();
    submit_validates_rows_and_focuses_the_first_bad_one();
    enter_in_a_row_submits_the_form();
    a_failed_submit_shows_the_error_on_the_row();
    records_seed_their_columns_and_hide_the_secret_one();
    reset_restores_the_seeded_rows();
    a_required_secret_blocks_the_submit();
    a_submit_hands_over_the_records();
    if (testing::failures() != 0) {
        testing::err() << testing::failures() << " failure(s)\n";
        return 1;
    }
    testing::out() << "field_array_app: ok\n";
    return 0;
}
