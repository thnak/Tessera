// SPDX-License-Identifier: MIT

// Paint text decoration, continued (split from paint_text_decoration_tests.cpp): the empty-field
// placeholder and computed text-align on editable text.

#include "paint_text_decoration_test_util.hpp"

namespace {

using namespace paint_decoration_test;

// Issue #1101: an empty field paints its placeholder at half alpha; a value or a composition
// replaces it.
bool test_placeholder() {
    StubStyles styles;
    styles.set(1, decoration_style());
    Node node(1);
    node.set_bounds({0, 0, 120, 20});
    PaintData data = text_payload("");
    data.decoration_mut() = decoration(0);
    data.decoration_mut()->placeholder = "Search";
    node.set_paint_data(data);
    RecordingSink empty;
    paint_scene(node, styles, empty);
    const Event* hint = empty.first(EventKind::Text);
    bool ok = expect(hint != nullptr && hint->text == "Search", "an empty field paints its hint");
    ok = expect(hint != nullptr && hint->color.a > 0.49f && hint->color.a < 0.51f,
                "the hint is painted at half alpha") &&
         ok;
    ok = expect(empty.count(EventKind::Fill) == 1, "the caret still draws over the hint") && ok;

    data.text = "ab";
    node.set_paint_data(data);
    RecordingSink filled;
    paint_scene(node, styles, filled);
    const Event* value = filled.first(EventKind::Text);
    ok = expect(value != nullptr && value->text == "ab" && value->color.a > 0.99f,
                "a non-empty field paints its value, not the hint") &&
         ok;

    data.text.clear();
    data.decoration_mut()->composition_active = true;
    data.decoration_mut()->preedit_text = "x";
    node.set_paint_data(data);
    RecordingSink composing;
    paint_scene(node, styles, composing);
    bool hint_seen = false;
    for (const Event& event : composing.events) {
        hint_seen = hint_seen || event.text == "Search";
    }
    return expect(!hint_seen, "an active composition hides the hint") && ok;
}

} // namespace

bool test_computed_text_align() {
    Node node(1);
    node.set_bounds({10, 20, 200, 40});
    StubStyles styles;
    styles.set(1, styled({{"font-size", "16px"}, {"color", "white"}, {"text-align", "right"}}));
    PaintData data = text_payload("abcde");
    data.decoration_mut() = decoration(5);
    node.set_paint_data(std::move(data));
    RecordingSink sink;
    paint_scene(node, styles, sink);
    const Event* text = sink.first(EventKind::Text);
    // 5 code points x 8 px = 40 px; right alignment puts the run at 10 + (200 - 40).
    return expect(text != nullptr && text->rect.x == 170.0f,
                  "an editable text node honors computed text-align");
}

} // namespace

int main() {
    bool ok = true;
    ok = test_placeholder() && ok;
    ok = test_computed_text_align() && ok;
    if (!ok) {
        std::cerr << "paint_text_decoration_extra: failed\n";
        return 1;
    }
    std::cout << "paint_text_decoration_extra: ok\n";
    return 0;
}
