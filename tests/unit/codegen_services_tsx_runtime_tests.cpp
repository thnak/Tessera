// SPDX-License-Identifier: MIT
//
// `useService<T>()` from TSX, end to end (ADR-050 section 3.1, issue #177). `Inbox.g.hpp` is
// generated at build time from `nav.push("/compose")` in a TSX click handler
// (codegen_services_tsx_emit), and this test mounts the component against a provided
// `demo::Navigator`, clicks, and checks the call reached it: the TSX said "push /compose", the
// Navigator saw "/compose". Resolution happens once, at mount; the click performs no registry
// lookup.

#include "Inbox.hpp"
#include "demo/services.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    demo::NavigatorImpl navigator;
    tessera::appfw::ServiceContext services;
    check(services.provide<demo::Navigator>(navigator).has_value(), "the Navigator is provided");
    check(services.freeze().has_value(), "the registry freezes");

    // ADR-050 section 3.1 item 6: the component lists its requirement, and the startup check finds
    // it satisfied here and missing from an empty scope, naming the TSX location.
    {
        const auto required = demo::Inbox::required_services();
        check(required.size() == 1, "the component lists one requirement");
        check(required[0].id == demo::Navigator::kServiceId, "the requirement carries the id");
        check(required[0].component == "Inbox", "the requirement names the component");
        check(required[0].source.find(":") != std::string_view::npos, "and the TSX location");
        tessera::appfw::RequiredService missing[1];
        check(tessera::appfw::find_missing_services(services, required, missing) == 0,
              "a scope that provides the service has nothing missing");
        tessera::appfw::ServiceContext empty;
        check(empty.freeze().has_value(), "an empty scope freezes");
        check(tessera::appfw::find_missing_services(empty, required, missing) == 1,
              "an empty scope is missing the service");
        check(missing[0].type == "demo::Navigator", "the missing entry names the interface");
    }

    demo::Inbox inbox;
    tessera::ui::Node root(900);
    inbox.build(root);
    inbox.mount(services);
    // The inline effect (`useEffect(() => { nav.push(route); }, [route])`, #1228) runs at mount.
    check(navigator.pushes() == 1 && navigator.last_route() == "/home",
          "mounting runs only the inline effect, which called the service once");

    tessera::appfw::reset_service_lookup_audit();
    {
        tessera::appfw::FrameScope frame;
        tessera::ui::Event click;
        click.type = tessera::ui::EventType::Click;
        check(!root.children().empty() && root.children()[0]->run_event_bindings(click) == 1,
              "the View has the generated click binding");
    }
    check(tessera::appfw::service_lookup_audit().in_frame == 0,
          "the handler's service call performs no registry lookup");
    check(navigator.pushes() == 2, "the click called Navigator::push once");
    check(navigator.last_route() == "/compose", "with the route the TSX wrote");

    // #1228: an effect whose body is a service call needs no native member. The update after the
    // click runs it once for the new dependency value and not again while the value is unchanged.
    inbox.update();
    check(navigator.pushes() == 3 && navigator.last_route() == "/next",
          "the inline effect called Navigator::push with the state it reads");
    inbox.update();
    check(navigator.pushes() == 3, "an update with an unchanged dependency does not re-run it");

    // #1221: a text field's `e.value` is a service-call argument, no native handler needed.
    inbox.handler_3(tessera::ui::TextChangeEvent{"query", "query", 5, 5});
    check(navigator.pushes() == 4, "the text change called Navigator::push");
    check(navigator.last_route() == "query", "with the field's text as the argument");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen services tsx runtime tests passed\n";
    return 0;
}
