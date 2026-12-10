// SPDX-License-Identifier: MIT
//
// `useMutation` from TSX, end to end (ADR-115, issue #1525). `EditForm.g.hpp` is generated at
// build time (codegen_mutation_tsx_emit); this test mounts it against a fake `MutationProvider`
// service and checks what the TSX promised: pending and error read as state, a second click while
// pending is refused, success runs `onSuccess` then invalidates the declared resource, failure
// carries the code and runs `onError`, a component without the service fails closed, and a
// completion after the component is gone is dropped.

#include "EditForm.hpp"
#include "demo/mutation_api.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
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

void click(tessera::ui::Node& root) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    check(!root.children().empty() && root.children()[0]->run_event_bindings(event) == 1,
          "the View has the generated click binding");
}

struct Rig {
    demo::FakeMutationApi api;
    tessera::appfw::ServiceContext services;

    Rig() {
        check(services.provide<demo::MutationApi>(api).has_value(), "the service is provided");
        check(services.freeze().has_value(), "the registry freezes");
    }
};

void test_pending_success_and_invalidation() {
    Rig rig;
    mutdemo::EditForm form;
    tessera::ui::Node root(900);
    form.build(root);
    form.mount(rig.services);
    form.update();
    const tessera::ui::Node& view = *root.children().front();
    check(text_of(view, 0) == "idle" && text_of(view, 1).empty() && text_of(view, 2) == "ok" &&
              text_of(view, 3) == "0",
          "before any call: idle, no error, ok, nothing saved");

    click(root);
    form.update();
    check(rig.api.calls.size() == 1 && rig.api.calls[0].first == "saveItem",
          "the click called the service method");
    check(rig.api.calls[0].second == "name=s3:bob;qty=i3;",
          "the arguments are the canonical key, one field per manifest parameter: " +
              rig.api.calls[0].second);
    check(text_of(view, 0) == "saving", "isPending is true while the call is in flight");

    click(root);
    form.update();
    check(rig.api.calls.size() == 1, "a second click while pending is refused");

    rig.api.complete(true);
    form.update();
    check(text_of(view, 0) == "idle" && text_of(view, 2) == "ok", "success clears pending");
    check(text_of(view, 3) == "1", "onSuccess ran");
    check(rig.api.invalidated.size() == 1 && rig.api.invalidated[0] == "loadCount",
          "the declared resource was invalidated after onSuccess");
    form.unmount();
}

void test_failure_carries_its_code() {
    Rig rig;
    mutdemo::EditForm form;
    tessera::ui::Node root(900);
    form.build(root);
    form.mount(rig.services);
    form.update();
    const tessera::ui::Node& view = *root.children().front();

    click(root);
    form.update();
    rig.api.complete(false, "http_422");
    form.update();
    check(text_of(view, 0) == "idle", "a failure clears pending");
    check(text_of(view, 1) == "http_422", "error holds the failure code");
    check(text_of(view, 2) == "failed", "isError is true");
    check(text_of(view, 3) == "99", "onError ran");
    check(rig.api.invalidated.empty(), "nothing is invalidated after a failure");

    click(root);
    form.update();
    check(text_of(view, 1).empty() && text_of(view, 2) == "ok",
          "a new call clears the previous error");
    rig.api.complete(true);
    form.unmount();
}

void test_no_service_fails_closed() {
    mutdemo::EditForm form;
    tessera::ui::Node root(900);
    form.build(root);
    form.update();
    const tessera::ui::Node& view = *root.children().front();
    click(root);
    form.update();
    check(text_of(view, 1) == "service_unavailable" && text_of(view, 0) == "idle",
          "a component that never mounted a service fails closed, not pending forever");
}

void test_a_completion_after_the_component_is_gone_is_dropped() {
    Rig rig;
    auto form = std::make_unique<mutdemo::EditForm>();
    tessera::ui::Node root(900);
    form->build(root);
    form->mount(rig.services);
    form->update();
    click(root);
    form->unmount();
    form.reset();
    rig.api.complete(true); // must not touch the destroyed component
    check(rig.api.invalidated.empty(), "no invalidation ran for a component that is gone");
}

} // namespace

int main() {
    test_pending_success_and_invalidation();
    test_failure_carries_its_code();
    test_no_service_fails_closed();
    test_a_completion_after_the_component_is_gone_is_dropped();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen mutation tsx tests passed\n";
    return 0;
}
