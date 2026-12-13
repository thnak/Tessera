// SPDX-License-Identifier: MIT
//
// `TextInputRuntime` single-line horizontal scroll (`scrollPolicy: "caret"`,
// docs/specs/text-editing-v1.md section 7): a value longer than the field scrolls under the
// caret instead of painting past the border, short text never scrolls, and Home pulls the
// window back to the start. Split out of `text_input_runtime_tests.cpp` so each file stays
// within the source-size limit.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "text_input_runtime_fixture.hpp"

namespace {

using namespace tessera::test::text_input;
using ui::Event;
using ui::EventType;
namespace key = ui::key;

// A single-line field's window follows the caret: text typed past the narrow box scrolls so the
// caret stays in view, Home pulls the window back to the start, and text that fits never scrolls.
// The runtime measures with the stub advance (8 px/code point) and the node's bounds width, so
// 20 code points in the fixture's 100 px field scroll by 160 - 100 = 60 px.
bool single_line_scroll_follows_caret() {
    Fixture fixture;
    tessera::ui::PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    fixture.input->set_paint_data(std::move(data));

    // Short text fits: no scroll.
    Event a = text_event('A');
    fixture.runtime.handle_event(a);
    fixture.runtime.publish_decoration();
    if (!expect(fixture.runtime.scroll_x() == 0.0f, "short text does not scroll")) {
        return false;
    }

    // A long value installed past the edge scrolls until the caret (at the end) is in view.
    fixture.controller.set_text("abcdefghijklmnopqrst");
    fixture.runtime.publish_decoration();
    const auto& scrolled = fixture.input->paint_data();
    if (!expect(scrolled && scrolled->decoration() && scrolled->decoration()->scroll_x == 60.0f,
                "long text publishes the scroll that keeps the caret in view")) {
        return false;
    }

    // Home pulls the window back to the start.
    Event home;
    home.type = EventType::KeyDown;
    home.key = key::kHome;
    fixture.runtime.handle_event(home);
    fixture.runtime.publish_decoration();
    const auto& at_start = fixture.input->paint_data();
    return expect(at_start && at_start->decoration() && at_start->decoration()->scroll_x == 0.0f,
                  "Home pulls the scroll window back to the start");
}

} // namespace

int main() {
    if (!single_line_scroll_follows_caret()) {
        return 1;
    }
    tessera::testing::out() << "text_input_scroll: ok\n";
    return 0;
}
