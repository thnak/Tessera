// SPDX-License-Identifier: MIT
//
// The framework WindowChrome title bar mounted in a real AppHost (docs/specs/window-chrome-v1.md
// section 8.1): the bar is the first child and the content starts below it (C1, C5), it is on top
// of the app tree's own ids (C3), its three controls are named buttons in the accessibility
// snapshot with the right action, the maximize glyph and label follow the window state, the hot
// control is mirrored from the metrics, the title stays blank until the font is ready, and the bar
// leaves the scene with the host. Deterministic: ManualClock, no window, no font.

#include "fake_hal.hpp"
#include "tessera/app/host.hpp"
#include "tessera/app/window_chrome.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/hal/chrome.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera;
using tessera::app::AppHost;
using tessera::app::ChromeVisualState;
using tessera::app::HostConfig;
using tessera::app::WindowChrome;
using tessera::app::WindowChromeOptions;
using tessera::hal::CaptionRegionKind;
using tessera::ui::Node;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "app_host_chrome: " << message << "\n";
        ++failures;
    }
}

struct HostStyles final : ui::a11y::StyleProvider {
    explicit HostStyles(AppHost& host)
        : host_(host) {}
    [[nodiscard]] ui::style::ComputedStyle compute(const Node& node) override {
        return host_.styles().compute(node);
    }
    AppHost& host_;
};

std::string inline_value(const Node& node, std::string_view name) {
    for (const auto& declaration : node.inline_style()) {
        if (declaration.name() == name) {
            return declaration.is_typed() ? ui::style::inline_value_text(declaration.typed())
                                          : std::string(declaration.value());
        }
    }
    return {};
}

std::string aria_label(const Node& node) {
    for (const auto& attribute : node.aria_attributes()) {
        if (attribute.name == "aria-label") {
            return std::string(attribute.value);
        }
    }
    return {};
}

struct Recorded {
    std::vector<CaptionRegionKind> commands;
};

void record(void* context, CaptionRegionKind kind) {
    static_cast<Recorded*>(context)->commands.push_back(kind);
}

} // namespace

int main() {
    runtime::ManualClock clock;
    runtime::RuntimeLoop loop(clock);
    Node root(1);
    Node& content = root.add_child(std::make_unique<Node>(2));
    content.set_element_kind("View");
    content.set_inline_style_text("height", "100px");

    HostConfig config;
    config.width = 400.0F;
    config.height = 200.0F;
    const ui::style::PreparedStyleSheet sheet = ui::style::prepare_stylesheet("");
    AppHost host(root, sheet, loop, config);

    Recorded recorded;
    WindowChromeOptions options;
    options.title = "Notes";
    options.record.background = {16, 20, 24};
    options.record.foreground = {230, 230, 230};
    options.record.scheme = hal::ChromeScheme::Dark;
    options.on_command = &record;
    options.command_context = &recorded;
    WindowChrome* chrome = host.mount_window_chrome(options);
    expect(chrome != nullptr && host.window_chrome() == chrome, "the bar mounts and is reachable");
    expect(host.mount_window_chrome(WindowChromeOptions{}) == chrome,
           "mounting again returns the same bar and ignores the options");
    expect(root.children().size() == 2 && root.children()[0].get() == &chrome->bar(),
           "the bar is the FIRST child of the root, before the app content");
    expect(chrome->bar().id() >= app::kChromeNodeIdBase && content.id() == 2,
           "the bar's ids are reserved away from the app's");

    (void)host.begin_frame(0.0);
    const auto bar_box = chrome->bar().bounds();
    expect(bar_box.x == 0.0F && bar_box.y == 0.0F && bar_box.width == 400.0F &&
               bar_box.height == 32.0F,
           "the bar fills the top 32 logical pixels at the window width");
    expect(content.bounds().y == 32.0F && content.bounds().height == 100.0F,
           "the app content area starts below the bar");

    // The controls: three named buttons, in the accessibility snapshot, pressable.
    {
        ui::a11y::A11ySnapshot snapshot;
        HostStyles styles(host);
        (void)ui::a11y::build_a11y_tree(root, styles, snapshot);
        int buttons = 0;
        std::vector<std::string> names;
        for (const ui::a11y::A11yNode& node : snapshot.nodes) {
            if (node.role == ui::a11y::Role::Button) {
                ++buttons;
                names.emplace_back(ui::a11y::name_of(node));
                expect(ui::a11y::has_action(node.actions, ui::a11y::Action::Press),
                       "a window control exposes the Press action: " + names.back());
                expect(node.bounds.width == 46.0F && node.bounds.height == 32.0F,
                       "a window control is the 46 x 32 platform metric: " + names.back());
            }
        }
        expect(buttons == 3, "exactly three buttons: minimise, maximise, close");
        expect(names.size() == 3 && names[0] == "Minimise" && names[1] == "Maximise" &&
                   names[2] == "Close",
               "the controls are named Minimise, Maximise and Close in order");
    }

    // The accessibility Press path: a click on a control reaches the command handler.
    {
        ui::Event click;
        click.type = ui::EventType::Click;
        chrome->control(CaptionRegionKind::Close)->run_event_bindings(click);
        chrome->control(CaptionRegionKind::Maximize)->run_event_bindings(click);
        chrome->control(CaptionRegionKind::Minimize)->run_event_bindings(click);
        expect(recorded.commands.size() == 3 && recorded.commands[0] == CaptionRegionKind::Close &&
                   recorded.commands[1] == CaptionRegionKind::Maximize &&
                   recorded.commands[2] == CaptionRegionKind::Minimize,
               "a click reaches the host command handler with the control's kind");
        expect(chrome->control(CaptionRegionKind::Drag) == nullptr,
               "only the three window controls are nodes");
    }

    // ADR-085 slices 7a/7b/7c: scalar geometry and keyword/colour values are stored typed, the
    // declaration owns no canonical text, and its readable text is derived on demand.
    {
        const Node& close = *chrome->control(CaptionRegionKind::Close);
        bool typed_width = false;
        for (const auto& declaration : close.inline_style()) {
            if (declaration.name() == "width") {
                const auto typed = declaration.typed();
                typed_width = declaration.property() == ui::style::PropertyId::Width &&
                              declaration.is_typed() && declaration.value().empty() &&
                              typed.tag == ui::style::ValueTag::Length &&
                              typed.as_float() == 46.0F && inline_value(close, "width") == "46px";
            }
        }
        expect(typed_width, "a window control's width is a typed 46px declaration with no text");
        expect(inline_value(close, "flex-shrink") == "0", "flex-shrink keeps its canonical text");
        expect(inline_value(chrome->bar(), "height") == "32px", "the bar height reads 32px");
        expect(inline_value(root, "width") == "400px" && inline_value(root, "height") == "200px",
               "the host root size is typed and reads back as px text");
        host.resize(320.0F, 240.0F, 1.0F);
        expect(inline_value(root, "width") == "320px" && inline_value(root, "height") == "240px",
               "a resize rewrites the typed root size");
        host.resize(400.0F, 200.0F, 1.0F);
    }

    // Window state follows the metrics: maximize <-> restore glyph and label, hot control, focus.
    {
        hal::WindowMetrics metrics = harness::testing::default_fake_metrics();
        metrics.logical_width = 400;
        metrics.logical_height = 200;
        metrics.maximized = true;
        host.set_window_metrics(metrics);
        expect(chrome->state().maximized, "the maximized state is mirrored");
        expect(aria_label(*chrome->control(CaptionRegionKind::Maximize)) == "Restore",
               "the maximise control is named Restore while maximized");
        metrics.maximized = false;
        host.set_window_metrics(metrics);
        expect(aria_label(*chrome->control(CaptionRegionKind::Maximize)) == "Maximise",
               "and Maximise again once restored");

        metrics.caption_hot = static_cast<std::uint8_t>(CaptionRegionKind::Close) + 1U;
        host.set_window_metrics(metrics);
        expect(inline_value(*chrome->control(CaptionRegionKind::Close), "background-color") ==
                   "rgb(232, 17, 35)",
               "a hot close button turns the platform red");
        expect(inline_value(*chrome->control(CaptionRegionKind::Minimize), "background-color") ==
                   "rgba(0, 0, 0, 0)",
               "the other controls stay transparent");
        metrics.caption_hot = static_cast<std::uint8_t>(CaptionRegionKind::Minimize) + 1U;
        host.set_window_metrics(metrics);
        expect(inline_value(*chrome->control(CaptionRegionKind::Minimize), "background-color")
                   .starts_with("rgba(230, 230, 230"),
               "a hot minimise button gets the foreground overlay");
        expect(inline_value(*chrome->control(CaptionRegionKind::Close), "background-color") ==
                   "rgba(0, 0, 0, 0)",
               "close is released when the pointer leaves it");

        metrics.caption_hot = 0;
        metrics.focused = false;
        host.set_window_metrics(metrics);
        expect(!chrome->state().focused, "a blurred window is mirrored");
        metrics.focused = true;
        host.set_window_metrics(metrics);
        expect(chrome->state() == ChromeVisualState{false, true, 0}, "the state returns to rest");
    }

    // The title: shown when ready, blank while the font is not, filled later; never a system font.
    {
        expect(chrome->title_shown() == "Notes", "the window title is shown");
        chrome->set_title_ready(false);
        expect(chrome->title_shown().empty(), "blank while the critical font is still loading");
        chrome->set_title("Notes - draft");
        expect(chrome->title_shown().empty(), "a title change stays blank until the font is ready");
        chrome->set_title_ready(true);
        expect(chrome->title_shown() == "Notes - draft", "the title fills in at P4");
    }

    // The bar is engine content: it leaves with the host and the app tree is as it was.
    {
        Node second_root(10);
        Node& kept = second_root.add_child(std::make_unique<Node>(11));
        {
            AppHost second(second_root, sheet, loop, config);
            (void)second.mount_window_chrome(WindowChromeOptions{});
            expect(second_root.children().size() == 2, "the bar is mounted for the second host");
        }
        expect(second_root.children().size() == 1 && second_root.children()[0].get() == &kept,
               "the bar leaves the scene with its host");
    }
    if (failures == 0) {
        tessera::testing::out() << "app_host_chrome: ok\n";
        return 0;
    }
    return 1;
}
