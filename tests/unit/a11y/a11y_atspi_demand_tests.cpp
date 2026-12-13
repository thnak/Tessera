// SPDX-License-Identifier: MIT
//
// The demand-driven AT-SPI tree: with it on, the bridge reports `demanded()` false until a client
// calls into one of its objects, a probe of the bus name does not count, the first call waits for
// the first publish, and the latch never resets. With it off (the default) the tree is wanted from
// the start, as it was before the mode existed.

#include "a11y_atspi_fixture.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <string>
#include <thread>

namespace {

using namespace a11y_atspi_test;
using a11y_dbus_test::expect;
using tessera::ui::a11y::kAccessibleInterface;

bool eager_by_default() {
    AtspiBridge bridge;
    return expect(bridge.demanded(), "a bridge that is not demand driven always wants the tree");
}

bool a_probe_is_not_a_client() {
    AtspiBridge bridge;
    bridge.set_demand_driven(true);
    bool ok = expect(!bridge.demanded(), "nothing has asked yet");
    (void)exchange(bridge, Call{path_of(0), "org.freedesktop.DBus.Peer", "Ping", "", {}});
    (void)exchange(bridge,
                   Call{path_of(0), "org.freedesktop.DBus.Introspectable", "Introspect", "", {}});
    ok = expect(!bridge.demanded(), "Peer and Introspectable do not latch") && ok;
    (void)exchange(bridge, Call{"/not/ours", std::string(kAccessibleInterface), "GetRole", "", {}});
    return expect(!bridge.demanded(), "a path outside the accessible tree does not latch") && ok;
}

bool the_first_client_call_latches_and_waits_for_the_first_publish() {
    AtspiBridge bridge;
    bridge.set_demand_driven(true);
    const A11ySnapshot snapshot = make_snapshot();
    // The UI thread builds and publishes once it sees the demand, a few milliseconds later.
    std::thread ui([&bridge, &snapshot] {
        while (!bridge.demanded()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        bridge.publish(snapshot);
    });
    const Exchange result =
        exchange(bridge, Call{path_of(1), std::string(kAccessibleInterface), "GetRole", "", {}});
    ui.join();
    return expect(bridge.demanded(), "the call latched the demand") && is_return(result, "u");
}

bool the_latch_never_resets() {
    AtspiBridge bridge;
    bridge.set_demand_driven(true);
    bridge.publish(make_snapshot());
    (void)exchange(bridge, Call{path_of(1), std::string(kAccessibleInterface), "GetRole", "", {}});
    bool ok = expect(bridge.demanded(), "latched by the first call");
    (void)exchange(bridge, Call{path_of(1), std::string(kAccessibleInterface), "GetRole", "", {}});
    return expect(bridge.demanded(), "and it stays latched") && ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = eager_by_default() && ok;
    ok = a_probe_is_not_a_client() && ok;
    ok = the_first_client_call_latches_and_waits_for_the_first_publish() && ok;
    ok = the_latch_never_resets() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "a11y_atspi_demand: ok\n";
    return 0;
}
