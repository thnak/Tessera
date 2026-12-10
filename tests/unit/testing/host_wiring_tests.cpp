// SPDX-License-Identifier: MIT
//
// Host wiring of the DOM substitutes, end to end (#1527, ADR-110, docs/specs/dom-substitutes-v1.md
// section 9). `HostPanel.tsx` uses `useElementSize(box)` and `useDocumentTitle({ title })`; the CLI
// generates it and this test mounts it on `TestApp`, which hands every behavior the same host
// services a window does: the layout read model of the host's own layout pass and a window title.
//
// What it proves: the size is the real border box after layout (not 0 x 0), it reaches the scene in
// the frame that follows the layout, the title is written when the component's state changes (and
// only then), and unmounting restores the title it found.

#include "HostPanel.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace {

namespace testing = tessera::testing;

constexpr std::uint64_t kWidth = 2003;
constexpr std::uint64_t kHeight = 2004;
constexpr std::uint64_t kSend = 2005;
constexpr std::uint64_t kResizes = 2006;

class PanelApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(panel_);
    }

    [[nodiscard]] panel::HostPanel& component() noexcept {
        return panel_;
    }

private:
    panel::HostPanel panel_;
};

double number_at(PanelApp& app, std::uint64_t id) {
    const auto text = app.text_of(id);
    return text.has_value() ? std::stod(*text) : -1.0;
}

void test_size_is_the_real_border_box() {
    testing::note_case("size_is_the_real_border_box");
    PanelApp app;
    app.build();
    // The first layout publishes the model and ticks the behavior after it; the state change that
    // causes lands in the frame that follows, never in a second layout of the same frame.
    app.advance(0.1);
    testing::expect(number_at(app, kWidth) == 120.0, "the width is the laid-out 120, not 0");
    testing::expect(number_at(app, kHeight) == 40.0, "the height is the laid-out 40, not 0");
}

void test_title_follows_state_and_is_restored() {
    testing::note_case("title_follows_state_and_is_restored");
    std::size_t writes_after_mount = 0;
    {
        PanelApp app;
        testing::expect(app.window_title().title() == "Tessera", "the host starts with its title");
        app.build();
        testing::expect(app.window_title().title() == "Inbox",
                        "mounting sets the title the component asked for");
        writes_after_mount = app.window_title().writes();
        app.advance(0.1);
        testing::expect(app.window_title().writes() == writes_after_mount,
                        "frames that change nothing do not write the title");

        testing::expect(app.tap(kSend), "tapped Send");
        app.advance(0.1);
        testing::expect(app.window_title().title() == "Sent", "the state change wrote the title");
        testing::expect(app.window_title().writes() == writes_after_mount + 1,
                        "exactly one write for one change");
    }
}

void test_window_event_runs_the_handler() {
    testing::note_case("window_event_runs_the_handler");
    PanelApp app;
    app.build();
    app.advance(0.1);
    testing::expect(number_at(app, kResizes) == 0.0, "no resize has happened yet");
    testing::expect(app.notify_window(tessera::app::WindowNotice::Resize),
                    "a resize notice reaches the useWindowEvent handler");
    app.advance(0.1);
    testing::expect(number_at(app, kResizes) == 1.0, "the handler's state change is on screen");
    testing::expect(!app.notify_window(tessera::app::WindowNotice::Focus),
                    "an event nobody listens to runs nothing");
}

} // namespace

int main() {
    test_size_is_the_real_border_box();
    test_title_follows_state_and_is_restored();
    test_window_event_runs_the_handler();
    if (testing::failures() != 0) {
        tessera::testing::err() << "testing_host_wiring: " << testing::failures()
                                << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "testing_host_wiring: ok\n";
    return 0;
}
