// SPDX-License-Identifier: MIT
//
// Headless runtime test of the library PinInput: the generated `PinDemo` instantiates
// `<PinInput>` seeded (`defaultValue="4821"`), numeric and disabled. Seeding fills the cells at
// build without firing callbacks; Ctrl+V on a focused cell reads the seeded TestApp clipboard
// through `useClipboardRead` and distributes it across the cells; a multi-character `EditText`
// commit distributes the same way. No GPU.

#include "PinDemo.hpp"
#include "PinInput.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string>
#include <vector>

namespace {

namespace testing = tessera::testing;
namespace ui = tessera::ui;

class PinApp final : public testing::TestApp {
public:
    PinApp()
        : TestApp(make_config()) {}

    void build_scene() override {
        mount(demo_);
    }

    [[nodiscard]] pininput_demo::PinDemo& demo() noexcept {
        return demo_;
    }
    [[nodiscard]] std::string text(std::uint64_t id) const {
        return text_of(id).value_or("<absent>");
    }

    // Every cell `TextInput` under the root, in tree order. The nodes carry the `TextInput`
    // element kind rather than a `textbox` role, so the kind is the collector's key.
    [[nodiscard]] std::vector<ui::Node*> cells() {
        std::vector<ui::Node*> out;
        collect(root(), out);
        return out;
    }

    bool focus_node(ui::Node* node) {
        return node != nullptr && pump().router().focus_manager().request_focus(node);
    }

    void send_key(ui::KeyCode code, ui::Modifier modifiers = ui::Modifier::None) {
        ui::InputEvent down;
        down.type = ui::InputEventType::KeyDown;
        down.key = code;
        down.modifiers = modifiers;
        send(down);
        ui::InputEvent up = down;
        up.type = ui::InputEventType::KeyUp;
        send(up);
        settle();
    }

    void send_edit_text(std::string_view committed) {
        ui::InputEvent event;
        event.type = ui::InputEventType::EditText;
        event.timestamp_s = now();
        event.text_size = static_cast<std::uint32_t>(committed.size());
        for (std::size_t i = 0; i < committed.size() && i < event.text.size(); ++i) {
            event.text[i] = committed[i];
        }
        send(event);
        settle();
    }

private:
    static void collect(ui::Node& node, std::vector<ui::Node*>& out) {
        if (node.focusable() && node.element_kind() == "TextInput") {
            out.push_back(&node);
        }
        for (const auto& child : node.children()) {
            collect(*child, out);
        }
    }

    static Config make_config() {
        Config config;
        config.stylesheet = ".tpin-row { display: flex; flex-direction: row; } "
                            ".tpin-cell { width: 32px; height: 32px; } "
                            ".tpin-input { width: 32px; height: 32px; }";
        return config;
    }

    pininput_demo::PinDemo demo_;
};

std::string seeded_cell(const pininput_demo::PinInput& pin, int which) {
    switch (which) {
    case 1:
        return pin.c1();
    case 2:
        return pin.c2();
    case 3:
        return pin.c3();
    case 4:
        return pin.c4();
    case 5:
        return pin.c5();
    default:
        return pin.c6();
    }
}

void test_seeding_fills_cells_without_callbacks() {
    testing::note_case("seeded_cells");
    PinApp app;
    app.build();
    app.settle();
    const auto cells = app.cells();
    testing::expect(cells.size() == 16, "four seeded + six numeric + six locked cells");
    if (cells.size() != 16) {
        return;
    }
    testing::expect_eq(app.text(9001), std::string("0"), "no onChange on mount");
    testing::expect_eq(app.text(9002), std::string("0"), "no onComplete on mount");
    const pininput_demo::PinInput& seeded = app.demo().child_2();
    testing::expect_eq(seeded_cell(seeded, 1), std::string("4"), "cell 1 seeded");
    testing::expect_eq(seeded_cell(seeded, 2), std::string("8"), "cell 2 seeded");
    testing::expect_eq(seeded_cell(seeded, 3), std::string("2"), "cell 3 seeded");
    testing::expect_eq(seeded_cell(seeded, 4), std::string("1"), "cell 4 seeded");
}

void test_paste_distributes_and_reports() {
    testing::note_case("ctrl_v_paste");
    PinApp app;
    app.build();
    app.settle();
    testing::expect(app.cells().size() == 16, "cells present for the paste");
    testing::expect(app.clipboard().write_text("987654").has_value(), "clipboard seeded");
    testing::expect(app.focus_node(app.demo().child_3().ref_r1()),
                    "the numeric first cell takes focus");
    // Logical letter keys use the upper-case ASCII code (key_code.hpp), which is what
    // `key_is(e, "v")` compares against.
    app.send_key('V', ui::Modifier::Control);
    const pininput_demo::PinInput& numeric = app.demo().child_3();
    testing::expect_eq(seeded_cell(numeric, 1), std::string("9"), "paste byte 1");
    testing::expect_eq(seeded_cell(numeric, 2), std::string("8"), "paste byte 2");
    testing::expect_eq(seeded_cell(numeric, 3), std::string("7"), "paste byte 3");
    testing::expect_eq(seeded_cell(numeric, 4), std::string("6"), "paste byte 4");
    testing::expect_eq(seeded_cell(numeric, 5), std::string("5"), "paste byte 5");
    testing::expect_eq(seeded_cell(numeric, 6), std::string("4"), "paste byte 6");
    testing::expect_eq(app.text(9001), std::string("10"), "one onChange for the distribution");
    testing::expect_eq(app.text(9002), std::string("10"), "one onComplete when full");
}

void test_numeric_paste_skips_non_digits() {
    testing::note_case("numeric_paste_filter");
    PinApp app;
    app.build();
    app.settle();
    testing::expect(app.clipboard().write_text("4-8-2-1").has_value(), "clipboard seeded");
    testing::expect(app.focus_node(app.demo().child_3().ref_r1()),
                    "the numeric first cell takes focus");
    app.send_key('V', ui::Modifier::Control);
    const pininput_demo::PinInput& numeric = app.demo().child_3();
    testing::expect_eq(seeded_cell(numeric, 1), std::string("4"), "digit 1");
    testing::expect_eq(seeded_cell(numeric, 2), std::string("8"), "digit 2");
    testing::expect_eq(seeded_cell(numeric, 3), std::string("2"), "digit 3");
    // The documented numeric bound collects digit bytes from the first six bytes of the paste,
    // so the trailing "1" at byte 7 is outside the window and cell 4 stays empty.
    testing::expect_eq(seeded_cell(numeric, 4), std::string(""), "byte 7 is outside the scan");
    testing::expect_eq(seeded_cell(numeric, 5), std::string(""), "no fifth digit");
    testing::expect_eq(app.text(9002), std::string("0"), "not complete with two cells empty");
}

void test_edit_text_commit_distributes() {
    testing::note_case("edit_text_distribution");
    PinApp app;
    app.build();
    app.settle();
    testing::expect(app.focus_node(app.demo().child_3().ref_r1()),
                    "the numeric first cell takes focus");
    app.send_edit_text("1357");
    const pininput_demo::PinInput& numeric = app.demo().child_3();
    testing::expect_eq(seeded_cell(numeric, 1), std::string("1"), "commit byte 1");
    testing::expect_eq(seeded_cell(numeric, 2), std::string("3"), "commit byte 2");
    testing::expect_eq(seeded_cell(numeric, 3), std::string("5"), "commit byte 3");
    testing::expect_eq(seeded_cell(numeric, 4), std::string("7"), "commit byte 4");
    testing::expect_eq(app.text(9001), std::string("10"), "one onChange for the commit");
}

// The cell wrappers see the keys of their field: arrows move, and Backspace in an empty cell clears
// the previous one. In a filled cell Backspace is the field's own edit.
void test_arrows_and_backspace_bubble() {
    testing::note_case("wrapper_keys");
    PinApp app;
    app.build();
    app.settle();
    const pininput_demo::PinInput& numeric = app.demo().child_3();
    testing::expect(app.focus_node(numeric.ref_r1()), "the numeric first cell takes focus");
    app.send_edit_text("12");
    const auto focused = [&app] { return app.pump().router().focus_manager().focused(); };
    testing::expect(focused() == numeric.ref_r3(), "focus lands after the last digit");
    app.send_key(ui::key::kArrowLeft);
    testing::expect(focused() == numeric.ref_r2(), "ArrowLeft moves to the previous cell");
    app.send_key(ui::key::kArrowRight);
    testing::expect(focused() == numeric.ref_r3(), "ArrowRight moves on");
    app.send_key(ui::key::kBackspace);
    testing::expect(focused() == numeric.ref_r2(), "Backspace in an empty cell moves back");
    testing::expect_eq(seeded_cell(numeric, 2), std::string(""), "and clears the previous cell");
    testing::expect_eq(seeded_cell(numeric, 1), std::string("1"), "one cell only");
    app.send_key(ui::key::kArrowLeft);
    app.send_key(ui::key::kBackspace);
    testing::expect(focused() == numeric.ref_r1(), "Backspace in a filled cell stays there");
    testing::expect_eq(seeded_cell(numeric, 1), std::string(""), "and clears it");
}

void test_disabled_never_pastes() {
    testing::note_case("disabled_no_paste");
    PinApp app;
    app.build();
    app.settle();
    testing::expect(app.clipboard().write_text("5555").has_value(), "clipboard seeded");
    // The locked PinInput's cells are indices 10..13; a disabled field takes no focus, so the
    // chord after focusing the numeric cell must leave the locked cells empty.
    testing::expect(app.focus_node(app.demo().child_3().ref_r1()),
                    "the numeric first cell takes focus");
    app.send_key('V', ui::Modifier::Control);
    const pininput_demo::PinInput& locked = app.demo().child_4();
    testing::expect_eq(seeded_cell(locked, 1), std::string(""), "locked cell 1 untouched");
    testing::expect_eq(seeded_cell(locked, 4), std::string(""), "locked cell 4 untouched");
}

} // namespace

int main() {
    test_seeding_fills_cells_without_callbacks();
    test_paste_distributes_and_reports();
    test_numeric_paste_skips_non_digits();
    test_edit_text_commit_distributes();
    test_arrows_and_backspace_bubble();
    test_disabled_never_pastes();
    if (testing::failures() != 0) {
        return 1;
    }
    testing::out() << "library pininput runtime tests passed\n";
    return 0;
}
