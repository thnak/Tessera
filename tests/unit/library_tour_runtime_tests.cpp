// SPDX-License-Identifier: MIT
//
// `Tour` end to end (issue #1616, docs/specs/components/Tour.md): the generated `TourDemo` page
// around packages/tessera-ui/Tour.tsx mounts over TestApp with the window's OverlayHost. The
// record-list steps drive the callout title/body/step count, the stable-id anchor follows the
// target's layout with the ring and scrim cutout, the controls call onStep/onClose, Escape closes,
// and a target that is gone centres the callout instead of closing the tour. No GPU, no wall clock.

#include "TourDemo.hpp"
#include "tessera/appfw/overlay_service.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/overlay/overlay.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_TOUR_CSS
#error "TESSERA_TOUR_CSS must be defined by the build"
#endif

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::fabs(a - b) < 1.0f;
}

bool rect_near(const tessera::rendering::rhi::Rect& rect, float x, float y, float width,
               float height) {
    return near(rect.x, x) && near(rect.y, y) && near(rect.width, width) &&
           near(rect.height, height);
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

bool has_class(const ui::Node& node, std::string_view token) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + std::string(token) + " ") != std::string::npos;
}

std::string texts_in(const ui::Node& node) {
    std::string out;
    const auto collect = [&out](const auto& self, const ui::Node& current) -> void {
        if (current.paint_data().has_value() && !current.paint_data()->text.empty()) {
            out += (out.empty() ? "" : "|") + current.paint_data()->text;
        }
        for (const auto& child : current.children()) {
            self(self, *child);
        }
    };
    collect(collect, node);
    return out;
}

void collect(const ui::Node& node, const std::function<bool(const ui::Node&)>& predicate,
             std::vector<const ui::Node*>& out) {
    if (predicate(node)) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect(*child, predicate, out);
    }
}

std::vector<const ui::Node*> all(const ui::Node& root,
                                 const std::function<bool(const ui::Node&)>& predicate) {
    std::vector<const ui::Node*> out;
    collect(root, predicate, out);
    return out;
}

const ui::Node* by_label(const ui::Node& root, std::string_view label) {
    const auto found = all(root, [label](const ui::Node& node) {
        return node.role() == "button" && aria(node, "aria-label") == label;
    });
    return found.empty() ? nullptr : found.front();
}

const ui::Node* by_class(const ui::Node& root, std::string_view token) {
    const auto found = all(root, [token](const ui::Node& node) { return has_class(node, token); });
    return found.empty() ? nullptr : found.front();
}

const ui::Node* by_element_id(const ui::Node& root, std::string_view id) {
    const auto found = all(root, [id](const ui::Node& node) { return node.element_id() == id; });
    return found.empty() ? nullptr : found.front();
}

void click(ui::Node& target) {
    ui::Event event;
    event.type = ui::EventType::Click;
    event.x = 1.0f;
    event.y = 1.0f;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    ui::dispatch_event_to(target, event);
}

void sync_trap(tessera::testing::TestApp& app) {
    ui::FocusManager& focus = app.pump().router().focus_manager();
    focus.set_root(app.root());
    focus.sync_focus_trap(app.root());
}

void settle_app(tessera::testing::TestApp& app) {
    (void)app.settle();
    app.settle_frame();
    (void)app.pump_once();
    app.settle_frame();
    sync_trap(app);
    app.settle_frame();
    sync_trap(app);
}

struct Fixture {
    Fixture()
        : app(config()) {
        overlay_service_.emplace(app.host().overlays());
        (void)app.provide<tessera::appfw::OverlayService>(*overlay_service_);
        (void)app.prepare();
        app.host().attach_input_router(app.pump().router());
        app.mount(page, *app.services());
        app.settle_frame();
        app.settle_frame();
    }

    ~Fixture() {
        page.unmount();
    }

    static tessera::testing::TestApp::Config config() {
        tessera::testing::TestApp::Config config;
        config.width = 390.0f;
        config.height = 844.0f;
        std::ifstream sheet(TESSERA_TOUR_CSS, std::ios::binary);
        const std::string css((std::istreambuf_iterator<char>(sheet)),
                              std::istreambuf_iterator<char>());
        config.stylesheet = css +
                            "\n.tourdemo { position: absolute; left: 0; top: 0; width: 390px; "
                            "height: 844px; }\n"
                            ".box { position: absolute; width: 120px; height: 40px; }\n"
                            "#tour-target-a { left: 40px; top: 60px; }\n"
                            "#tour-target-b { left: 200px; top: 300px; }\n";
        return config;
    }

    [[nodiscard]] std::size_t modal_open() {
        return app.host().overlays().size(ui::OverlayLayer::Modal);
    }

    [[nodiscard]] ui::Node* layer() {
        return app.host().overlays().layer_node(ui::OverlayLayer::Modal);
    }

    tessera::testing::TestApp app;
    tour_demo::TourDemo page;
    std::optional<tessera::appfw::HostOverlayService> overlay_service_;
};

void expect_callout(Fixture& f, std::string_view title, std::string_view body,
                    std::string_view count) {
    ui::Node* layer = f.layer();
    check(layer != nullptr, "a modal layer exists");
    if (layer == nullptr) {
        return;
    }
    const std::string text = texts_in(*layer);
    check(text.find(title) != std::string::npos, "callout title " + std::string(title));
    check(text.find(body) != std::string::npos, "callout body " + std::string(body));
    check(text.find(count) != std::string::npos, "step count " + std::string(count));
}

void expect_target_ring(Fixture& f, std::string_view target_id, float x, float y) {
    ui::Node* layer = f.layer();
    const ui::Node* ring = by_class(f.app.root(), "tessera-overlay-ring");
    check(layer != nullptr && ring != nullptr, "the anchor ring exists");
    if (ring != nullptr) {
        check(rect_near(ring->world_bounds(), x - 4.0f, y - 4.0f, 128.0f, 48.0f),
              "the ring surrounds target " + std::string(target_id));
    }
    const auto strips = all(f.app.root(), [](const ui::Node& node) {
        return has_class(node, "tessera-overlay-scrim-strip");
    });
    check(strips.size() == 4, "the cutout scrim has four strips");
    if (strips.size() == 4) {
        check(rect_near(strips[0]->world_bounds(), 0.0f, 0.0f, 390.0f, y - 4.0f) &&
                  rect_near(strips[1]->world_bounds(), 0.0f, y + 44.0f, 390.0f,
                            844.0f - (y + 44.0f)) &&
                  rect_near(strips[2]->world_bounds(), 0.0f, y - 4.0f, x - 4.0f, 48.0f) &&
                  rect_near(strips[3]->world_bounds(), x + 124.0f, y - 4.0f, 390.0f - (x + 124.0f),
                            48.0f),
              "the cutout leaves the target visible for " + std::string(target_id));
    }
}

} // namespace

int main() {
    Fixture f;
    check(f.modal_open() == 0, "closed: no modal entry");
    ui::Node* start = const_cast<ui::Node*>(by_label(f.app.root(), "Start"));
    check(start != nullptr, "the demo's Start button exists");
    if (start == nullptr) {
        return 1;
    }

    // Step 1: title, body, count, controls and the ring/cutout on target A.
    click(*start);
    settle_app(f.app);
    check(f.page.open(), "Start opens the tour");
    check(f.modal_open() == 1, "one modal entry is open");
    expect_callout(f, "First", "Body one", "1 of 2");
    ui::Node* layer_node = f.layer();
    check(layer_node != nullptr, "the modal layer holds the callout");
    if (layer_node == nullptr) {
        return 1;
    }
    check(by_label(*layer_node, "Previous") == nullptr, "Previous is hidden on the first step");
    const ui::Node* next = by_label(*layer_node, "Next");
    const ui::Node* skip = by_label(*layer_node, "Skip");
    check(next != nullptr && skip != nullptr, "Next and Skip are shown");
    check(by_label(*layer_node, "Finish") == nullptr, "Finish is hidden before the last step");
    expect_target_ring(f, "tour-target-a", 40.0f, 60.0f);
    const ui::Node* callout = by_class(*layer_node, "ttour");
    check(callout != nullptr && callout->role() == "dialog" &&
              aria(*callout, "aria-label") == "Getting started",
          "the callout is a dialog named by label");

    // Next moves to step 2 and the anchor follows target B.
    if (next == nullptr) {
        return 1;
    }
    click(*const_cast<ui::Node*>(next));
    settle_app(f.app);
    check(f.page.step() == 2, "Next calls onStep(step + 1)");
    expect_callout(f, "Second", "Body two", "2 of 2");
    layer_node = f.layer();
    check(layer_node != nullptr && by_label(*layer_node, "Previous") != nullptr,
          "Previous is shown after the first step");
    check(layer_node != nullptr && by_label(*layer_node, "Next") == nullptr,
          "Next is hidden on the last step");
    const ui::Node* finish = layer_node != nullptr ? by_label(*layer_node, "Finish") : nullptr;
    check(finish != nullptr, "Finish is shown on the last step");
    expect_target_ring(f, "tour-target-b", 200.0f, 300.0f);

    // Previous goes back; Finish calls onClose and closes the modal entry.
    const ui::Node* previous = layer_node != nullptr ? by_label(*layer_node, "Previous") : nullptr;
    if (previous != nullptr) {
        click(*const_cast<ui::Node*>(previous));
        settle_app(f.app);
        check(f.page.step() == 1, "Previous calls onStep(step - 1)");
        expect_callout(f, "First", "Body one", "1 of 2");
    }
    layer_node = f.layer();
    if (layer_node != nullptr) {
        click(*const_cast<ui::Node*>(by_label(*layer_node, "Next")));
        settle_app(f.app);
    }
    layer_node = f.layer();
    finish = layer_node != nullptr ? by_label(*layer_node, "Finish") : nullptr;
    check(finish != nullptr, "Finish exists after advancing to the last step");
    if (finish != nullptr) {
        click(*const_cast<ui::Node*>(finish));
        settle_app(f.app);
        check(!f.page.open() && f.modal_open() == 0, "Finish calls onClose");
    }

    // Skip closes from any step; Escape reaches onDismiss -> onClose.
    start = const_cast<ui::Node*>(by_label(f.app.root(), "Start"));
    if (start != nullptr) {
        click(*start);
        settle_app(f.app);
        layer_node = f.layer();
        skip = layer_node != nullptr ? by_label(*layer_node, "Skip") : nullptr;
        check(skip != nullptr && f.modal_open() == 1, "reopened with Skip shown");
        if (skip != nullptr) {
            click(*const_cast<ui::Node*>(skip));
            settle_app(f.app);
            check(!f.page.open() && f.modal_open() == 0, "Skip calls onClose");
        }
    }
    start = const_cast<ui::Node*>(by_label(f.app.root(), "Start"));
    if (start != nullptr) {
        click(*start);
        settle_app(f.app);
        check(f.modal_open() == 1, "reopened for Escape");
        check(f.app.host().overlays().handle_escape(), "Escape dismisses the modal");
        settle_app(f.app);
        check(!f.page.open() && f.modal_open() == 0, "Escape reaches onDismiss and onClose");
    }

    // A target that is gone centres the callout and keeps the tour open (FR5).
    ui::Node* target = const_cast<ui::Node*>(by_element_id(f.app.root(), "tour-target-a"));
    check(target != nullptr && target->parent() != nullptr, "target A is in the scene");
    if (target != nullptr && target->parent() != nullptr) {
        static_cast<void>(target->parent()->remove_child(*target));
    }
    f.page.set_step(1);
    settle_app(f.app);
    start = const_cast<ui::Node*>(by_label(f.app.root(), "Start"));
    if (start != nullptr) {
        click(*start);
        settle_app(f.app);
        check(f.page.open() && f.modal_open() == 1,
              "a missing target never closes the tour silently");
        expect_callout(f, "First", "Body one", "1 of 2");
        const ui::Node* centered = by_class(f.app.root(), "ttour");
        if (centered != nullptr) {
            const tessera::rendering::rhi::Rect box = centered->world_bounds();
            check(near(box.x + box.width * 0.5f, 195.0f) && near(box.y + box.height * 0.5f, 422.0f),
                  "the callout is centred in the viewport");
        }
        const ui::Node* ring = by_class(f.app.root(), "tessera-overlay-ring");
        check(ring != nullptr && ring->world_bounds().width == 0.0f,
              "the ring is hidden when the target is gone");
    }

    return failures == 0 ? 0 : 1;
}
