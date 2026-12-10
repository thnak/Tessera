// SPDX-License-Identifier: MIT
//
// A zustand-shim store from TSX, end to end (issue #1102). `Badge.g.hpp` and
// `CartStore.store.hpp` are generated at build time from a file that declares the store and a
// component that reads it (codegen_store_tsx_emit). This test provides the generated
// `tessera::store::CartStore` as a service, mounts the component and drives the actions: the
// component shows the seeded state, an action re-renders it once per flush however many sets it
// applies, a set that changes nothing schedules nothing, `get()` and parameters are read, and an
// unmounted component is no longer notified.

#include "tessera/testing/err_stream.hpp"
#include "Badge.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string text_of(const tessera::ui::Node& view, std::size_t index) {
    const auto& children = view.children();
    if (index >= children.size() || !children[index]->paint_data().has_value()) {
        return "<none>";
    }
    return children[index]->paint_data()->text;
}

} // namespace

int main() {
    tessera::ui::UpdateScheduler scheduler;
    tessera::store::CartStore store(scheduler);
    check(store.state().get().count == 0 && store.state().get().label == "cart",
          "the observable is seeded with the initial field values");
    tessera::appfw::ServiceContext services;
    check(services.provide<tessera::store::CartStore>(store).has_value(), "the store is provided");
    check(services.freeze().has_value(), "the registry freezes");

    demo::Badge badge;
    tessera::ui::Node root(900);
    badge.build(root);
    badge.attach_scheduler(scheduler);
    badge.mount(services);
    badge.update();
    const tessera::ui::Node& view = *root.children().front();
    check(text_of(view, 0) == "cart" && text_of(view, 1) == "0",
          "the first render shows the seeded state");
    check(store.state().observer_count() == 1, "mount subscribed once to the store");

    (void)scheduler.flush();
    store.add(3);
    store.add(4);
    (void)scheduler.flush();
    check(store.state().get().count == 7, "an action applies its set against the current state");
    check(text_of(view, 1) == "7", "two actions in one tick render once, with the last state");

    store.twice();
    (void)scheduler.flush();
    check(store.state().get().count == 14 && text_of(view, 1) == "14",
          "get() inside a set reads the current state");

    store.rename("renamed");
    (void)scheduler.flush();
    check(text_of(view, 0) == "renamed" && store.state().get().count == 14,
          "a string parameter sets one member and leaves the others");

    // #1235: a text field's `e.value` is a store action argument, no native handler needed.
    badge.handler_2(tessera::ui::TextChangeEvent{"typed", "typed", 5, 5});
    (void)scheduler.flush();
    check(store.state().get().label == "typed" && text_of(view, 0) == "typed",
          "the text change called the store action with the field's text");

    store.add(0);
    const auto idle = scheduler.flush();
    check(idle.updated == 0 && !scheduler.pending(), "a set that changes nothing runs no update");

    store.reset();
    (void)scheduler.flush();
    check(text_of(view, 0) == "cart" && text_of(view, 1) == "0",
          "a set of several members restores them together");

    badge.unmount();
    check(store.state().observer_count() == 0, "unmount unsubscribed from the store");
    store.add(5);
    (void)scheduler.flush();
    check(text_of(view, 1) == "0", "an unmounted component is not updated");

    // Persistence codec (issue #1227): the scalar members survive encode/decode, a missing field
    // keeps the initial value and an unknown one is ignored.
    using tessera::store::CartStore;
    const CartStore::State saved{9, "sa\tved\n"};
    check(CartStore::persist_decode(CartStore::persist_encode(saved)) == saved,
          "the generated persist codec round-trips the state");
    check(CartStore::persist_decode("count\t4\nextra\tz\n") == CartStore::State{4, "cart"},
          "an unknown field is ignored and a missing one keeps its initial value");
    check(CartStore::kPersistVersion == 1, "a store starts at persist version 1");

    badge.detach_scheduler(scheduler);
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen store tsx runtime tests passed\n";
    return 0;
}
