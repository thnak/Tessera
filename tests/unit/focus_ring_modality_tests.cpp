// SPDX-License-Identifier: MIT

// The focus ring shows for keyboard focus only (interaction-defaults-v1 section 8): a programmatic
// move keeps the modality of the last press, and the library frames that draw the ring for their
// input (InputGroup, NumberInput) draw none for pointer focus.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <fstream>
#include <memory>
#include <string>

namespace {

namespace key = tessera::ui::key;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::KeyCode;
using tessera::ui::Modifier;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::has_state;
using tessera::ui::style::PseudoState;
using tessera::ui::style::SceneStyleTree;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "focus_ring_modality: " << message << "\n";
        ++failures;
    }
}

bool ringed(const Node& node) {
    return has_state(node.pseudo_state(), PseudoState::FocusVisible);
}

InputEvent press(KeyCode code, Modifier modifiers = Modifier::None) {
    InputEvent event;
    event.type = InputEventType::KeyDown;
    event.key = code;
    event.modifiers = modifiers;
    return event;
}

InputEvent pointer(float x, float y) {
    InputEvent event;
    event.type = InputEventType::PointerDown;
    event.x = x;
    event.y = y;
    return event;
}

Node& add(Node& parent, tessera::ui::NodeId id, float y, const char* class_name, bool focusable) {
    auto node = std::make_unique<Node>(id);
    node->set_focusable(focusable);
    node->set_bounds({0, y, 100, 40});
    node->set_class_name(class_name);
    return parent.add_child(std::move(node));
}

void programmatic_moves_keep_the_modality() {
    Node root(1);
    root.set_bounds({0, 0, 300, 300});
    Node& first = add(root, 2, 0, "", true);
    Node& second = add(root, 3, 50, "", true);
    InputRouter router;
    auto& focus = router.focus_manager();
    focus.set_root(root);

    expect(focus.request_focus(&first) && !ringed(first), "no input yet: no ring");

    (void)router.dispatch(root, press(key::kEnter));
    expect(focus.request_focus(&second) && ringed(second), "a move after a key press is ringed");
    expect(!ringed(first), "the previous target loses the ring");
    expect(focus.request_focus(&second) && ringed(second), "refocusing keeps the ring");

    (void)router.dispatch(root, pointer(10, 10));
    expect(focus.focused() == &first && !ringed(first), "a pointer press draws no ring");
    expect(focus.request_focus(&second) && !ringed(second), "a move after a press has no ring");
    focus.clear_focus();
    expect(focus.request_focus(&first) && !ringed(first), "restore after a press has no ring");

    for (const InputEvent& chord : {press('K', Modifier::Control), press('K', Modifier::Meta),
                                    press(key::kAlt), press(key::kControl)}) {
        (void)router.dispatch(root, chord);
    }
    expect(focus.request_focus(&second) && !ringed(second), "a chord is not keyboard navigation");

    (void)router.dispatch(root, press(key::kF1, Modifier::Shift));
    expect(focus.request_focus(&first) && ringed(first), "a Shift key press counts");

    // A modal trap moves focus in and back with the modality of its trigger.
    Node& dialog = add(root, 4, 100, "", false);
    Node& action = add(dialog, 5, 100, "", true);
    expect(focus.set_modal_root(&dialog) && ringed(action), "modal first focus is ringed");
    focus.clear_modal_root();
    expect(focus.focused() == &first && ringed(first), "modal restore is ringed");
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// `:has(:focus-visible)` is answered from an ancestor bit, so it keeps a sheet subtree-local.
void ring_within_is_local() {
    expect(compile_stylesheet(".a:has(:focus-visible) { color: red; }").subtree_local(),
           "the ring-within form is local");
    expect(!compile_stylesheet(".a:has(> :focus-visible) { color: red; }").subtree_local(),
           "a child argument is a structural :has()");
    expect(!compile_stylesheet(".a:has(input:focus-visible) { color: red; }").subtree_local(),
           "a typed argument is a structural :has()");
}

// The frame around a focusable input, as InputGroup and NumberInput compose it.
void library_frame(const std::string& path, const char* frame_class) {
    const auto sheet = compile_stylesheet(read_file(path));
    Node root(1);
    root.set_bounds({0, 0, 300, 300});
    Node& frame = add(root, 2, 0, frame_class, false);
    Node& input = add(frame, 3, 0, "", true);
    InputRouter router;
    SceneStyleTree tree(root);
    const auto outline = [&] {
        const auto style = tree.compute(sheet, frame);
        const auto value = style.find("outline-style");
        return value != nullptr && std::string(*value) == "solid";
    };

    expect(!outline(), path + ": no ring without focus");
    (void)router.dispatch(root, pointer(10, 10));
    expect(router.focus_manager().focused() == &input, path + ": the press focuses the input");
    expect(!outline(), path + ": pointer focus draws no ring");
    router.focus_manager().clear_focus();
    (void)router.dispatch(root, press(key::kTab));
    expect(router.focus_manager().focused() == &input && outline(),
           path + ": keyboard focus rings the frame");
    router.focus_manager().clear_focus();
    expect(!outline(), path + ": the ring goes with the focus");
    expect(!has_state(root.pseudo_state(), PseudoState::FocusVisibleWithin) &&
               !has_state(frame.pseudo_state(), PseudoState::FocusVisibleWithin),
           path + ": the ancestor bits go with the focus");
}

} // namespace

int main() {
    programmatic_moves_keep_the_modality();
    ring_within_is_local();
    library_frame(TESSERA_INPUT_GROUP_CSS, "tigr-frame");
    library_frame(TESSERA_NUMBER_INPUT_CSS, "tni-row");
    return failures == 0 ? 0 : 1;
}
