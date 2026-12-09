// SPDX-License-Identifier: MIT
//
// `useIntersection`, `ref.scrollIntoView()` and `useClipboardRead` from TSX (ADR-110, issue
// #1527), end to end under TestApp: `Feed.g.hpp` is generated at build time from
// tests/fixtures/dom_tsx/Feed.tsx by the real code generator, laid out by the host with a real
// stylesheet, and driven by taps.

#include "Feed.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"

#include <string>

namespace {

namespace testing = tessera::testing;

class FeedApp final : public testing::TestApp {
public:
    FeedApp()
        : TestApp(make_config()) {}

    void build_scene() override {
        mount(feed_);
    }

    [[nodiscard]] domtsx::Feed& feed() noexcept {
        return feed_;
    }
    [[nodiscard]] std::string text(std::uint64_t id) const {
        return text_of(id).value_or("<absent>");
    }

private:
    static Config make_config() {
        Config config;
        config.stylesheet =
            ".viewport { display: flex; flex-direction: column; width: 200px; height: 100px; } "
            ".row { width: 200px; height: 60px; flex-shrink: 0; }";
        return config;
    }

    domtsx::Feed feed_;
};

void test_the_last_row_starts_hidden_and_scrolls_into_view() {
    testing::note_case("scroll_into_view_and_intersection");
    FeedApp app;
    app.build();
    app.settle();
    testing::expect_eq(app.text(3010), std::string("last hidden"),
                       "the third row is below a 100 px viewport");
    testing::expect(app.tap(3011), "Reveal taps");
    app.settle();
    testing::expect_eq(app.text(3010), std::string("last visible"),
                       "scrollIntoView brought it in and the observer saw it");
    testing::expect(app.tap(3012), "Top taps");
    app.settle();
    testing::expect_eq(app.text(3010), std::string("last hidden"),
                       "scrolling the first row back hides the last again");
}

void test_clipboard_read_follows_its_state_driven_option() {
    testing::note_case("clipboard_read_option_reevaluated");
    FeedApp app;
    app.build();
    app.settle();
    testing::expect(app.clipboard().write_text("pasted text").has_value(),
                    "the clipboard is seeded");
    testing::expect_eq(app.text(3014), std::string("paste idle"), "nothing is read while inactive");
    testing::expect(app.tap(3013), "Paste taps");
    app.settle();
    // `active` is `paste`, a state cell: the generated base re-evaluates the option at the top of
    // the flush and the behavior reads the host-supplied clipboard on the rising edge.
    testing::expect_eq(app.text(3014), std::string("pasted text"), "the paste arrived");
    testing::expect(app.feed().beh_clip_read(), "read is reported");
    testing::expect(!app.feed().beh_clip_failed(), "and nothing failed");
}

} // namespace

int main() {
    test_the_last_row_starts_hidden_and_scrolls_into_view();
    test_clipboard_read_follows_its_state_driven_option();
    if (testing::failures() != 0) {
        return 1;
    }
    tessera::testing::out() << "dom tsx scroll tests passed\n";
    return 0;
}
