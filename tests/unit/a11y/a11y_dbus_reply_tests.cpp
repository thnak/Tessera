// SPDX-License-Identifier: MIT
//
// The reply-provenance rule and the request budget shared by the in-tree D-Bus clients (issue
// #1485). Every case is pure over its arguments, so it runs on every lane with no bus, socket or
// clock.

#include "tessera/dbus/poll_budget.hpp"
#include "tessera/dbus/reply.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

using tessera::dbus::kBusDaemonName;
using tessera::dbus::PollBudget;
using tessera::dbus::reply_sender_ok;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dbus_reply: " << message << "\n";
        ++g_failures;
    }
}

void sender_rule() {
    expect(reply_sender_ok(":1.9", ":1.9"), "the expected unique-name owner is accepted");
    expect(reply_sender_ok(kBusDaemonName, kBusDaemonName), "the daemon is accepted");
    expect(reply_sender_ok(":1.9", kBusDaemonName),
           "the daemon may answer for a name it cannot route");
    expect(!reply_sender_ok(":1.9", ":1.66"), "another connection is refused");
    expect(!reply_sender_ok(":1.9", ""), "a reply with no sender is refused (fail closed)");
    expect(!reply_sender_ok("", ":1.9"), "no expected owner means nothing can be accepted");
    expect(!reply_sender_ok("", ""), "both empty is refused");
    expect(!reply_sender_ok(kBusDaemonName, ":1.9"),
           "a service reply cannot stand in for the daemon's");
}

void poll_budget() {
    // A poll count alone: the wall-clock bound is disabled at zero seconds.
    PollBudget polls{2, 0.0, 0.0};
    polls.begin(100.0);
    expect(!polls.expired(500.0), "a disabled deadline never expires on time");
    expect(polls.spend_poll(), "first empty read leaves the budget alive");
    expect(!polls.spend_poll(), "second empty read spends the count");
    expect(polls.expired(100.0), "a spent poll count is expired");

    // A deadline alone: the peer always has data, so no poll is ever spent, and only time ends it.
    PollBudget timed{1000, 2.0, 0.0};
    timed.begin(100.0);
    expect(!timed.expired(100.0), "the deadline starts at begin()");
    expect(!timed.expired(101.99), "inside the deadline");
    expect(timed.expired(102.0), "at the deadline");
    expect(timed.expired(900.0), "past the deadline");

    // begin() re-anchors the deadline to the clock it is given.
    PollBudget again{1000, 5.0, 0.0};
    again.begin(10.0);
    expect(!again.expired(14.0), "re-anchored deadline still has time");
    expect(again.expired(15.0), "re-anchored deadline is absolute on the caller's clock");

    PollBudget none{0, 10.0, 0.0};
    none.begin(0.0);
    expect(none.expired(0.0), "no polls is expired immediately");
}

} // namespace

int main() {
    sender_rule();
    poll_budget();
    if (g_failures != 0) {
        return 1;
    }
    tessera::testing::out() << "dbus_reply: ok\n";
    return 0;
}
