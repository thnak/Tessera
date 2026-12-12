// SPDX-License-Identifier: MIT
//
// The declarative <Overlay> from TSX, end to end (ADR-081, issues #1048 and #1059). `Menu.g.hpp` is
// generated at build time from a file with an `<Overlay open anchor onDismiss>` whose content has
// its own state-driven text and handler (codegen_overlay_emit). This test mounts it over a real
// OverlayHost reached through the built-in OverlayService and checks what the element promises:
// `open` is the only input that opens or closes the entry, the content is the owning component's
// own subtree (its state and handlers are the component's, and it survives a close), a host
// dismissal reaches `onDismiss` so the component sets its state, and unmounting the component
// takes the content back and closes the entry.

#include "Menu.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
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

// Every text of the subtree, in tree order, joined with "|".
void collect(const tessera::ui::Node& node, std::string& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out += (out.empty() ? "" : "|") + node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::string texts(const tessera::ui::Node& root) {
    std::string out;
    collect(root, out);
    return out;
}

void click(tessera::ui::Node& target) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    event.x = 1.0f;
    event.y = 1.0f;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    tessera::ui::dispatch_event_to(target, event);
}

// The first Button under `node` whose caption is `caption`.
tessera::ui::Node* button_with(tessera::ui::Node& node, std::string_view caption) {
    if (node.element_kind() == "Button" && texts(node) == caption) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (tessera::ui::Node* found = button_with(*child, caption)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    using tessera::ui::OverlayLayer;

    tessera::ui::UpdateScheduler scheduler;
    // The host and its root outlive the component: the binding closes its entry on the host.
    tessera::ui::Node root(900);
    tessera::ui::OverlayHost host(root);
    tessera::appfw::HostOverlayService overlays(host);
    tessera::appfw::ServiceContext services;
    check(services.provide<tessera::appfw::OverlayService>(overlays).has_value(),
          "the overlay service is provided");
    check(services.freeze().has_value(), "the registry freezes");

    demo::Menu menu;
    menu.build(root);
    menu.attach_scheduler(scheduler);
    menu.mount(services);
    menu.update(); // the host's first render after mount
    tessera::ui::Node& view = *root.children().front();

    check(host.size() == 0, "closed: no entry is open");
    check(texts(view) == "Open|picked=none|after",
          "closed: the content is not in the scene: " + texts(view));

    // open={true}: one entry, mounted at the next flush, holding the component's own subtree.
    tessera::ui::Node* trigger = menu.ref_trigger();
    check(trigger != nullptr, "the anchor ref is assigned at build");
    if (trigger == nullptr) {
        return 1;
    }
    click(*trigger);
    // The handler trailer schedules the update now (a synchronous apply_state() would rebuild
    // lists under the running dispatch); the pipeline's flush is what lands the open edge.
    (void)scheduler.flush();
    check(menu.open(), "the handler set open");
    check(host.size() == 1 && host.size(OverlayLayer::Overlay) == 1,
          "open: one entry on the overlay layer");
    check(host.flush(), "the host mounts the entry");
    check(host.has_placed(), "the entry is placed against the anchor options");
    tessera::ui::Node* layer = host.layer_node(OverlayLayer::Overlay);
    check(layer != nullptr && texts(*layer) == "Pick A|inside=none",
          "open: the content is mounted in the layer: " +
              (layer != nullptr ? texts(*layer) : std::string("<no layer>")));

    // The content is the owner's own subtree: its handler writes the owner's state and both the
    // overlay text and the text outside it follow.
    tessera::ui::Node* pick = layer != nullptr ? button_with(*layer, "Pick A") : nullptr;
    check(pick != nullptr, "the content button is reachable");
    if (pick != nullptr) {
        click(*pick);
        (void)scheduler.flush();
        check(texts(*layer) == "Pick A|inside=a", "the content follows the state");
        check(texts(view) == "Open|picked=a|after", "the owner's own text follows the same state");
    }

    // A host dismissal (Escape) reaches onDismiss; the component sets its state; the entry closes.
    check(host.handle_escape(), "Escape dismisses the overlay-layer entry");
    (void)scheduler.flush(); // onDismiss's state write lands at the next pipeline flush
    check(!menu.open(), "onDismiss set open to false");
    (void)host.flush();
    check(host.size() == 0, "dismissed: no entry is open");
    layer = host.layer_node(OverlayLayer::Overlay);
    check(layer == nullptr || texts(*layer).empty(), "dismissed: the layer is empty");

    // Reopened by the prop: the same subtree (its state survived the close) is mounted again.
    click(*trigger);
    (void)scheduler.flush();
    (void)host.flush();
    layer = host.layer_node(OverlayLayer::Overlay);
    check(layer != nullptr && texts(*layer) == "Pick A|inside=a",
          "reopened: the same content, state kept: " +
              (layer != nullptr ? texts(*layer) : std::string("<no layer>")));

    // Unmounting the component takes the content back and closes the entry before the host would
    // destroy the content root.
    menu.unmount();
    (void)host.flush();
    check(host.size() == 0, "unmounted: no entry is open");
    layer = host.layer_node(OverlayLayer::Overlay);
    check(layer == nullptr || texts(*layer).empty(), "unmounted: the layer is empty");

    return failures == 0 ? 0 : 1;
}
