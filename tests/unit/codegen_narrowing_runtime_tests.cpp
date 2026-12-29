// SPDX-License-Identifier: MIT
//
// Issue #1533 end to end: the headers `codegen_narrowing_emit` generated compile, and every guard
// form over a nullable value shows the right text while the value is present and while it is
// absent.

#include "Early.hpp"
#include "Guards.hpp"
#include "Live.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check_eq(const std::string& actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

// Every non-empty text under `node`, pre-order, joined with `|`.
void collect(const ui::Node& node, std::string& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out += (out.empty() ? "" : "|") + node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::string texts(const ui::Node& root) {
    std::string out;
    collect(root, out);
    return out;
}

demo::gen::User alice() {
    return demo::gen::User{.name = "Ann",
                           .active = true,
                           .age = 7,
                           .address = demo::gen::Address{.city = "Hue"},
                           .nick = "A",
                           .pet = demo::gen::Pet{.name = "Rex"}};
}

constexpr std::string_view kAbsent = "tern none|anon|not none|null none|pet none|Go";
constexpr std::string_view kPresent =
    "and Ann|tern Ann|chain Ann|Ann|Ann|not Ann|strict Ann|loose Ann|undef Ann|null Ann|or Ann|"
    "chainq Hue|nested Hue|nick A|pet Rex|card Ann|Go";

void test_guard_forms_follow_the_prop() {
    demo::Guards page;
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    page.build(root);
    page.mount();
    page.attach_scheduler(scheduler);
    check_eq(texts(root), kAbsent, "an omitted prop shows only the absent branches");
    const auto set = [&](std::optional<demo::gen::User> user) {
        page.prop_user_ = std::move(user);
        page.mark_all_dirty();
        page.schedule_update();
        scheduler.flush();
    };
    set(alice());
    check_eq(texts(root), kPresent, "a present value shows every guarded form");
    set(demo::gen::User{.name = "Bo", .active = false, .age = 1});
    check_eq(
        texts(root),
        "and Bo|tern Bo|Bo|Bo|not Bo|strict Bo|loose Bo|undef Bo|null Bo|or Bo|pet none|card Bo|Go",
        "absent nested members hide what reads through them");
    set(std::nullopt);
    check_eq(texts(root), kAbsent, "the guarded nodes leave with the value");
    page.detach_scheduler(scheduler);
    page.unmount();
}

void test_early_return() {
    demo::Early page;
    ui::Node root{2000};
    page.build(root);
    check_eq(texts(root), "early none", "the early branch");
    page.prop_user_ = alice();
    page.mark_all_dirty();
    page.update();
    check_eq(texts(root), "early Ann", "the rest of the body reads the value");
    page.prop_user_ = std::nullopt;
    page.mark_all_dirty();
    page.update();
    check_eq(texts(root), "early none", "back to the early branch");
}

struct LiveRig {
    demo::Live page;
    ui::Node root{3000};

    LiveRig() {
        page.build(root);
    }

    // Clicks the `index`th child of the component's root view and runs the update after it.
    void click(std::size_t index) {
        ui::Event event;
        event.type = ui::EventType::Click;
        if (root.children().empty() || root.children()[0]->children().size() <= index) {
            check_eq("", "a child", "the clicked view exists");
            return;
        }
        root.children()[0]->children()[index]->run_event_bindings(event);
        page.update();
    }
};

void test_state_forms_follow_the_setters() {
    LiveRig rig;
    const std::string_view empty = "nobody -|-|no nick|empty nick|flag off";
    check_eq(texts(rig.root), empty, "every value starts absent");
    rig.click(0);
    rig.click(1);
    rig.click(2);
    check_eq(texts(rig.root), empty, "a handler check skips an absent value");

    rig.page.set_who(alice());
    rig.page.set_nick("Zed");
    rig.page.set_count(3);
    rig.page.set_flag(true);
    rig.page.update();
    check_eq(texts(rig.root), "Ann Ann|-|Ann|card Ann|nick Zed|Zed|Zed|count 3|flag on",
             "present values show");
    rig.click(0);
    check_eq(rig.page.seen(), "Ann", "a guarded read in an if");
    rig.click(1);
    check_eq(rig.page.seen(), "early Ann", "a read after an early return");
    rig.click(2);
    check_eq(rig.page.seen(), "Ann", "a guarded call");
    rig.click(3);
    check_eq(rig.page.seen(), "render Ann", "a handler inside a render guard");
    rig.click(4);
    check_eq(std::to_string(rig.page.who()->age), "8", "a guarded record update");
    rig.click(5);
    check_eq(rig.page.seen(), "age 8", "a guarded ternary statement");

    // JavaScript truthiness: an empty string, zero and false are present but falsy.
    rig.page.set_nick("");
    rig.page.set_count(0);
    rig.page.set_flag(false);
    rig.page.set_who(std::nullopt);
    rig.page.update();
    check_eq(texts(rig.root), "nobody Ann|age 8|no nick|empty nick|flag off",
             "falsy values take the falsy branch");
    rig.click(4);
    rig.click(5);
    check_eq(rig.page.seen(), "gone", "the absent side of a ternary statement");
}

void test_loop_item_member() {
    LiveRig rig;
    rig.page.prop_users_ = {alice(), demo::gen::User{.name = "Bo", .active = false, .age = 1}};
    rig.page.mark_all_dirty();
    rig.page.update();
    check_eq(texts(rig.root), "nobody -|-|no nick|empty nick|flag off|owns Rex",
             "only the row with the member reads it");
}

} // namespace

int main() {
    test_guard_forms_follow_the_prop();
    test_early_return();
    test_state_forms_follow_the_setters();
    test_loop_item_member();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen narrowing runtime tests passed\n";
    return 0;
}
