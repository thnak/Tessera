// SPDX-License-Identifier: MIT
//
// The navigation blocker, the query and the unload guard (docs/specs/navigation-v1.md section 4,
// ADR-105; issues #1528 and #1529): what `useBlocker` and `useSearchParams` of the router shim
// lower to, asserted over the real `NavController` and `NavRouterService`.

#include "appfw_navigation_test_support.hpp"
#include "tessera/appfw/navigation_unload_guard.hpp"
#include "tessera/appfw/router_service.hpp"

namespace nav_test {
namespace {

using tessera::appfw::NavRouterService;
using tessera::appfw::NavUnloadGuard;
using tessera::appfw::TerminateVote;

void flush(Harness& harness) {
    (void)harness.controller.commit();
    (void)harness.scheduler.flush();
}

void a_blocker_holds_a_push_until_proceed() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    expect(nav.push("/orders").has_value(), "a push before the blocker is applied");
    nav.set_blocking(true);
    const auto held = nav.push("/settings");
    expect(!held.has_value() && held.error().code == NavigationErrorCode::Blocked,
           "a push under a blocker is Blocked");
    expect(nav.active()->route_id == "orders" && nav.depth() == 2, "the stack is unchanged");
    expect(nav.held(), "the request is held");
    expect(nav.proceed().has_value(), "proceed applies it");
    expect(nav.active()->route_id == "settings" && nav.depth() == 3, "the held push landed");
    expect(!nav.held(), "nothing is held afterwards");
    expect(nav.blocking(), "the blocker itself stays until the guard says otherwise");
}

void reset_block_drops_the_held_request() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    nav.set_blocking(true);
    (void)nav.push("/orders");
    nav.reset_block();
    expect(!nav.held() && nav.depth() == 1, "reset drops the request and changes nothing");
    const auto again = nav.proceed();
    expect(!again.has_value() && again.error().code == NavigationErrorCode::NothingHeld,
           "proceed with nothing held is NothingHeld");
}

void a_back_and_a_replace_and_a_pop_to_are_held() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    (void)nav.push("/orders");
    (void)nav.push("/settings");
    const std::uint64_t root = nav.stack().front().entry_id;
    nav.set_blocking(true);
    const BackResult back = nav.back();
    expect(back.outcome == BackOutcome::Blocked && tessera::appfw::back_consumed(back.outcome),
           "a held back is consumed, so the host does not also exit");
    expect(nav.depth() == 3, "back did not pop");
    expect(nav.proceed().has_value() && nav.depth() == 2, "proceed replays the back");
    const auto replaced = nav.replace("/search");
    expect(!replaced.has_value() && replaced.error().code == NavigationErrorCode::Blocked,
           "a replace is held");
    expect(nav.proceed().has_value() && nav.active()->route_id == "search" && nav.depth() == 2,
           "proceed replays the replace as a replace");
    const auto popped = nav.pop_to(root);
    expect(!popped.has_value() && popped.error().code == NavigationErrorCode::Blocked,
           "pop_to is held");
    expect(nav.proceed().has_value() && nav.depth() == 1, "proceed replays the pop_to");
}

void the_latest_held_request_wins() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    nav.set_blocking(true);
    (void)nav.push("/orders");
    (void)nav.push("/settings");
    expect(nav.proceed().has_value() && nav.active()->route_id == "settings",
           "only the latest request is held");
    expect(nav.depth() == 2, "and it replays once");
}

void unguarded_requests_pass_a_blocker() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    (void)nav.push("/orders");
    nav.set_blocking(true);
    expect(nav.push("/orders").value() == tessera::appfw::PushOutcome::DuplicateIgnored,
           "a duplicate-ignored push has nothing to hold");
    expect(!nav.held(), "and holds nothing");
    expect(nav.reset_to("/settings").has_value() && nav.depth() == 1,
           "reset_to is a programmatic reset, not guarded");
    expect(nav.set_query("page", "2").has_value(), "a query edit is not guarded");
}

void unblocking_drops_what_was_held() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    nav.set_blocking(true);
    (void)nav.push("/orders");
    nav.set_blocking(false);
    expect(!nav.held(), "the guard going away drops its request");
    expect(nav.push("/orders").has_value() && nav.depth() == 2, "and navigation is free again");
}

void the_route_publishes_the_held_state_at_the_frame_boundary() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    nav.set_blocking(true);
    (void)nav.push("/orders");
    expect(!nav.route().get().blocked, "a held request is not visible before the frame boundary");
    flush(harness);
    expect(nav.route().get().blocked, "the snapshot says blocked");
    nav.reset_block();
    flush(harness);
    expect(!nav.route().get().blocked, "and unblocked after reset");
}

void the_router_service_is_the_tsx_surface() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    expect(router.block_state().get() == "unblocked", "a fresh blocker is unblocked");
    router.push("/orders");
    router.block(true);
    router.push("/settings");
    expect(router.last_error() == NavigationErrorCode::Blocked, "the hold is last_error");
    flush(harness);
    expect(router.block_state().get() == "blocked", "block_state reads blocked");
    router.proceed();
    expect(router.last_error() == NavigationErrorCode::None, "proceed succeeds");
    flush(harness);
    expect(router.block_state().get() == "unblocked", "block_state returns to unblocked");
    expect(router.pathname().get() == "/settings", "and the location moved");
    router.back();
    router.reset_block();
    flush(harness);
    expect(router.block_state().get() == "unblocked" && router.pathname().get() == "/settings",
           "reset keeps the location");
    router.proceed();
    expect(router.last_error() == NavigationErrorCode::NothingHeld, "nothing left to proceed");
}

void the_unload_guard_defers_termination_while_blocking() {
    Harness harness;
    (void)harness.controller.push("/");
    NavUnloadGuard guard(harness.controller);
    expect(guard.on_terminate_requested() == TerminateVote::Allow, "no blocker, no veto");
    harness.controller.set_blocking(true);
    expect(guard.on_terminate_requested() == TerminateVote::Defer,
           "a blocking form defers the close");
    harness.controller.set_blocking(false);
    expect(guard.on_terminate_requested() == TerminateVote::Allow, "saving releases it");
}

void keyed_holds_do_not_release_each_other() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    router.set_block("Form.first", true);
    router.set_block("Form.second", true);
    router.set_block("Form.third", false);
    expect(harness.controller.blocking(), "two true keys and a false one block");
    router.set_block("Form.first", false);
    expect(harness.controller.blocking(), "one key left after clearing the first");
    router.set_block("Form.first", false);
    router.set_block("Form.absent", false);
    expect(harness.controller.blocking(),
           "clearing a key twice or an absent one takes nothing else");
    router.set_block("Form.second", true);
    expect(harness.controller.blocking(), "setting a key twice is one hold");
    router.set_block("Form.second", false);
    expect(!harness.controller.blocking(), "the last key cleared unblocks");
    router.block(true);
    router.set_block("Form.first", true);
    router.set_block("Form.first", false);
    expect(harness.controller.blocking(), "the manual flag is independent of the keys");
    router.block(false);
    expect(!harness.controller.blocking(), "and clears on its own");
    router.push("/orders");
    router.set_block("Form.first", true);
    router.push("/settings");
    router.set_block("Form.first", false);
    flush(harness);
    expect(harness.controller.active()->route_id == "orders" && !harness.controller.held(),
           "clearing the last key drops the held request, as releasing the flag does");
}

void the_router_service_is_the_unload_guard() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    expect(router.on_terminate_requested() == TerminateVote::Allow, "no hold, no veto");
    router.set_block("Form.first", true);
    expect(router.on_terminate_requested() == TerminateVote::Defer,
           "a blocker held through the service defers the close");
    router.set_block("Form.first", false);
    expect(router.on_terminate_requested() == TerminateVote::Allow, "released");
}

void set_query_pairs_apply_together_and_report_the_first_refusal() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders");
    router.set_query2("a", "1", "b", "2");
    router.set_query3("c", "3", "d", "4", "e", "5");
    router.set_query4("a", "", "f", "6", "g", "7", "h", "8");
    flush(harness);
    expect(router.search().get() == "?b=2&c=3&d=4&e=5&f=6&g=7&h=8",
           "every pair is applied in order and an empty value removes");
    expect(router.last_error() == NavigationErrorCode::None, "no refusal");
    router.set_query2("", "x", "i", "9");
    expect(router.last_error() == NavigationErrorCode::CapacityExceeded,
           "the first refusal is reported");
    flush(harness);
    expect(router.query("i").get() == "9", "the later pair is still applied");
}

void query_int_reads_a_number_and_zero_otherwise() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders?n=42&neg=-7&bad=4x&big=99999999999&empty=");
    flush(harness);
    expect(router.query_int("n").get() == 42 && router.query_int("neg").get() == -7,
           "decimal integers read");
    expect(router.query_int("bad").get() == 0 && router.query_int("big").get() == 0 &&
               router.query_int("absent").get() == 0,
           "garbage, overflow and absent read 0");
    router.set_query("n", "8");
    flush(harness);
    expect(router.query_int("n").get() == 8, "a set republishes the int");
}

void a_pushed_path_carries_its_query() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders?page=2&q=a%20b");
    flush(harness);
    expect(router.query("page").get() == "2" && router.query("q").get() == "a b",
           "the query keys are read decoded");
    expect(router.search().get() == "?page=2&q=a%20b", "location.search is the encoded query");
    expect(router.query("absent").get().empty(), "an absent key is empty");
    expect(router.pathname().get() == "/orders", "the path has no query");
}

void set_query_edits_in_place_and_removes_on_empty() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders");
    tessera::appfw::Observable<std::string>& page = router.query("page");
    router.set_query("page", "3");
    expect(page.get().empty(), "a set is not visible before the frame boundary");
    flush(harness);
    expect(page.get() == "3" && router.search().get() == "?page=3", "the set is published");
    expect(harness.controller.depth() == 2, "history does not grow");
    router.set_query("page", "4");
    router.set_query("q", "x");
    flush(harness);
    expect(page.get() == "4" && router.search().get() == "?page=4&q=x", "edits keep entry order");
    router.set_query("page", "");
    flush(harness);
    expect(page.get().empty() && router.search().get() == "?q=x", "an empty value removes the key");
    router.back();
    flush(harness);
    expect(router.search().get().empty(), "the previous entry has its own (empty) query");
}

void the_query_is_bounded() {
    Harness harness;
    (void)harness.controller.push("/");
    NavRouterService router(harness.controller, harness.scheduler);
    router.push("/orders");
    for (std::size_t index = 0; index < NavController::kMaxQueryKeys; ++index) {
        router.set_query("k" + std::to_string(index), "v");
    }
    expect(router.last_error() == NavigationErrorCode::None, "up to the bound is accepted");
    router.set_query("overflow", "v");
    expect(router.last_error() == NavigationErrorCode::CapacityExceeded, "one more is refused");
    router.set_query("k0", std::string(NavController::kMaxQueryBytes + 1, 'x'));
    expect(router.last_error() == NavigationErrorCode::CapacityExceeded, "a long value is refused");
    router.set_query("", "v");
    expect(router.last_error() == NavigationErrorCode::CapacityExceeded, "an empty key is refused");
}

void the_query_distinguishes_duplicate_pushes() {
    Harness harness;
    (void)harness.controller.push("/");
    NavController& nav = harness.controller;
    (void)nav.push("/orders?page=1");
    const auto same = nav.push("/orders?page=1");
    expect(same.value() == tessera::appfw::PushOutcome::DuplicateIgnored,
           "the same query is a duplicate");
    const auto other = nav.push("/orders?page=2");
    expect(other.value() == tessera::appfw::PushOutcome::Committed, "another query is a new entry");
}

} // namespace
} // namespace nav_test

int main() {
    nav_test::a_blocker_holds_a_push_until_proceed();
    nav_test::reset_block_drops_the_held_request();
    nav_test::a_back_and_a_replace_and_a_pop_to_are_held();
    nav_test::the_latest_held_request_wins();
    nav_test::unguarded_requests_pass_a_blocker();
    nav_test::unblocking_drops_what_was_held();
    nav_test::the_route_publishes_the_held_state_at_the_frame_boundary();
    nav_test::the_router_service_is_the_tsx_surface();
    nav_test::the_unload_guard_defers_termination_while_blocking();
    nav_test::keyed_holds_do_not_release_each_other();
    nav_test::the_router_service_is_the_unload_guard();
    nav_test::set_query_pairs_apply_together_and_report_the_first_refusal();
    nav_test::query_int_reads_a_number_and_zero_otherwise();
    nav_test::a_pushed_path_carries_its_query();
    nav_test::set_query_edits_in_place_and_removes_on_empty();
    nav_test::the_query_is_bounded();
    nav_test::the_query_distinguishes_duplicate_pushes();
    return nav_test::g_failures;
}