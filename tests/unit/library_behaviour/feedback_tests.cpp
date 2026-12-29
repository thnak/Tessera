// SPDX-License-Identifier: MIT
//
// Behaviour of InfiniteScroll, PullToRefresh and QRCode (their docs/specs/components pages): paging
// requests, the touch pull through the gesture pipeline, the buttons that do the same without a
// gesture, and the symbol's name and geometry.

#include "AnimatedIconFixturePage.hpp"
#include "FeedbackFixturePage.hpp"
#include "harness.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/scroll.hpp"

namespace {

using namespace library_behaviour;
using Page = Fixture<libbehaviour::FeedbackFixturePage>;

Page make() {
    return Page{"spinner.css", "infinite-scroll.css", "pull-to-refresh.css", "qrcode.css",
                "../../tests/unit/library_behaviour/feedback_rows.css"};
}

ui::Node* scroller(Page& f, std::string_view group) {
    ui::Node* outer = f.by("group", group);
    if (outer == nullptr) {
        return nullptr;
    }
    std::vector<ui::Node*> found;
    collect(
        *outer,
        [](const ui::Node& at) {
            return has_class(at, "tfeed-scroll") || has_class(at, "tptr-scroll");
        },
        found);
    return found.empty() ? nullptr : found.front();
}

void test_infinite_scroll() {
    Page f = make();
    check(f.by("group", "Feed") != nullptr, "InfiniteScroll: a group named by label");
    // Three 40 px rows leave the 320 px view unfilled: the next page is asked for without a scroll,
    // and only once while loading.
    check_eq(f.calls(), "load;", "InfiniteScroll: an unfilled view asks for more");
    check_eq(aria(f.by("group", "Feed"), "aria-busy"), "true", "InfiniteScroll: busy");
    check(f.by("progressbar", "Loading") != nullptr, "InfiniteScroll: the loading spinner");
    f.click(f.by("button", "Deliver"));
    check_eq(f.calls(), "", "InfiniteScroll: a full view does not ask");
    check_eq(aria(f.by("group", "Feed"), "aria-busy"), "false", "InfiniteScroll: idle");

    ui::Node* view = scroller(f, "Feed");
    check(view != nullptr, "InfiniteScroll: the content scrolls");
    if (view == nullptr) {
        return;
    }
    ui::scroll_to(*view, 0.0f, 10000.0f);
    f.settle();
    check_eq(f.calls(), "load;", "InfiniteScroll: the end asks for more");
    // A failed load leaves the content as it was: no retry loop, and the button asks again.
    f.click(f.by("button", "Fail"));
    check_eq(f.calls(), "", "InfiniteScroll: a failed load is not retried by itself");
    ui::Node* more = f.by("button", "Load more");
    check(more != nullptr, "InfiniteScroll: a Load more button");
    f.focus(more);
    f.press(key::kEnter);
    check_eq(f.calls(), "load;", "InfiniteScroll: Enter on Load more asks");
    // Deliver until the page says there is nothing more.
    f.click(f.by("button", "Deliver"));
    ui::scroll_to(*view, 0.0f, 10000.0f);
    f.settle();
    f.click(f.by("button", "Deliver"));
    check(f.by("button", "Load more") == nullptr, "InfiniteScroll: no button at the end");
    check(text_of(f.by("group", "Feed")).find("End of feed") != std::string::npos,
          "InfiniteScroll: the end text");
    f.calls();
    ui::scroll_to(*view, 0.0f, 10000.0f);
    f.settle();
    check_eq(f.calls(), "", "InfiniteScroll: nothing is asked after the end");
}

// A touch drag from (x, y) down by `distance`, released unless `hold`.
void drag(Page& f, ui::Node& node, float distance, ui::PointerKind kind, bool hold = false) {
    const auto box = node.world_bounds();
    ui::InputEvent event;
    event.pointer_id = 3;
    event.pointer_kind = kind;
    event.is_primary = true;
    event.button = ui::PointerButton::Left;
    event.x = box.x + 20.0f;
    event.y = box.y + 20.0f;
    event.type = ui::InputEventType::PointerDown;
    f.send(event);
    const int steps = 10;
    for (int i = 1; i <= steps; ++i) {
        f.app.clock().advance(0.05);
        event.type = ui::InputEventType::PointerMove;
        event.y = box.y + 20.0f + distance * static_cast<float>(i) / static_cast<float>(steps);
        f.send(event);
    }
    f.settle();
    if (!hold) {
        f.app.clock().advance(0.2);
        f.send(event);
        event.type = ui::InputEventType::PointerUp;
        f.send(event);
        f.settle();
    }
}

void test_pull_to_refresh() {
    Page f = make();
    f.app.pump().enable_gestures();
    f.calls();
    ui::Node* view = scroller(f, "Inbox");
    check(view != nullptr, "PullToRefresh: the content scrolls");
    if (view == nullptr) {
        return;
    }
    drag(f, *view, 60.0f, ui::PointerKind::Touch);
    check_eq(f.calls(), "", "PullToRefresh: a short pull does nothing");
    drag(f, *view, 200.0f, ui::PointerKind::Mouse);
    check_eq(f.calls(), "", "PullToRefresh: a mouse does not pull");

    drag(f, *view, 200.0f, ui::PointerKind::Touch, true);
    check(text_of(f.by("group", "Inbox")).find("Release to refresh") != std::string::npos,
          "PullToRefresh: the indicator asks for the release");
    ui::InputEvent up;
    up.pointer_id = 3;
    up.pointer_kind = ui::PointerKind::Touch;
    up.is_primary = true;
    up.button = ui::PointerButton::Left;
    up.x = view->world_bounds().x + 20.0f;
    up.y = view->world_bounds().y + 220.0f;
    up.type = ui::InputEventType::PointerUp;
    f.app.clock().advance(0.2);
    f.send(up);
    f.settle();
    check_eq(f.calls(), "refresh;", "PullToRefresh: releasing past the threshold refreshes");
    check_eq(aria(f.by("group", "Inbox"), "aria-busy"), "true", "PullToRefresh: busy");
    check(f.by("progressbar", "Refreshing") != nullptr, "PullToRefresh: the spinner");
    check_eq(aria(f.by("button", "Refresh"), "aria-disabled"), "true",
             "PullToRefresh: the button is disabled while refreshing");
    f.click(f.by("button", "Refresh"));
    drag(f, *view, 200.0f, ui::PointerKind::Touch);
    check_eq(f.calls(), "", "PullToRefresh: nothing starts while refreshing");

    f.click(f.by("button", "Done"));
    f.focus(f.by("button", "Refresh"));
    f.press(key::kEnter);
    check_eq(f.calls(), "refresh;", "PullToRefresh: the button refreshes from the keyboard");
    f.click(f.by("button", "Done"));

    // Away from the top a downward drag scrolls back and does not pull.
    ui::scroll_to(*view, 0.0f, 60.0f);
    f.settle();
    drag(f, *view, 200.0f, ui::PointerKind::Touch);
    check_eq(f.calls(), "", "PullToRefresh: only a pull from the top refreshes");
}

void test_qrcode() {
    Page f = make();
    ui::Node* symbol = f.by("img", "Invite code");
    check(symbol != nullptr, "QRCode: an img named by label");
    if (symbol == nullptr) {
        return;
    }
    const auto box = symbol->world_bounds();
    check(box.width == 160.0f && box.height == 160.0f, "QRCode: the md box is square");
    check(f.by("img", "Invite code") != nullptr && text_of(symbol).empty(),
          "QRCode: no message for a value that fits");
    f.click(f.by("button", "Change"));
    check(f.by("img", "Invite code") != nullptr, "QRCode: a new value keeps the symbol");
    f.click(f.by("button", "Clear"));
    check(text_of(f.by("img", "Invite code")).empty(), "QRCode: an empty value is not an error");
}

// `TestApp::advance` hands the frame a zero step, so CSS animations are moved by the host's own
// frame verb here.
template<typename Page_> void run_for(Page_& f, double seconds) {
    for (double at = 0.0; at < seconds; at += 0.1) {
        (void)f.app.host().begin_frame(0.1);
        f.app.host().end_frame();
    }
    f.settle();
}

void test_animated_icon() {
    using IconPage = Fixture<libbehaviour::AnimatedIconFixturePage>;
    IconPage f{"icon.css", "icons/animated-icons.css"};
    auto& animations = f.app.host().animations();
    const auto paths = [&f] {
        std::vector<ui::Node*> found;
        collect(
            f.app.root(), [](const ui::Node& at) { return has_class(at, "ticon-path"); }, found);
        return found.size();
    };
    ui::Node* icon = f.by("img", "Status");
    check(icon != nullptr, "AnimatedIcon: an img named by label");
    check(paths() == 0, "AnimatedIcon: an unknown name draws nothing");
    check(icon != nullptr && icon->world_bounds().width > 0.0f,
          "AnimatedIcon: the box stays without a symbol");
    check(!f.all([](const ui::Node& at) { return at.role() == "presentation"; }).empty(),
          "AnimatedIcon: an unlabelled icon is presentation");

    f.click(f.by("button", "Draw"));
    check(paths() == 2, "AnimatedIcon: one Path per animated part");
    check(animations.active() > 0, "AnimatedIcon: the drawing runs");
    run_for(f, 2.0);
    check(animations.active() == 0, "AnimatedIcon: a finite animation ends and stays ended");

    f.click(f.by("button", "Ring"));
    run_for(f, 2.0);
    check(animations.active() > 0, "AnimatedIcon: a looping icon keeps running");
    f.click(f.by("button", "Clear"));
    check(paths() == 0, "AnimatedIcon: an empty name removes the symbol");

    IconPage reduced{"icon.css", "icons/animated-icons.css"};
    reduced.app.host().set_reduced_motion(true);
    reduced.click(reduced.by("button", "Ring"));
    std::vector<ui::Node*> found;
    collect(
        reduced.app.root(), [](const ui::Node& at) { return has_class(at, "ticon-path"); }, found);
    check(found.size() == 3, "AnimatedIcon: reduced motion still draws the icon");
    check(reduced.app.host().animations().active() == 0,
          "AnimatedIcon: reduced motion runs nothing");
}

} // namespace

int main() {
    test_animated_icon();
    test_infinite_scroll();
    test_pull_to_refresh();
    test_qrcode();
    return library_behaviour::failures == 0 ? 0 : 1;
}
