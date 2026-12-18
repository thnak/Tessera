// SPDX-License-Identifier: MIT
//
// SafeArea in the app host (issue #223, docs/specs/safe-area-v1.md sections 4 and 6): a node with a
// safe-area spec gets its padding or margin from the window metrics before layout, the keyboard
// inset eases per edge under the manual clock, reduced motion jumps, and a static window with
// unchanged insets does no layout work.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <memory>

namespace {

using tessera::ui::Node;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_safe_area: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(float a, float b) {
    return std::fabs(a - b) < 0.5f;
}

constexpr double kFrame = 1.0 / 60.0;

tessera::hal::WindowMetrics phone() {
    tessera::hal::WindowMetrics metrics;
    metrics.logical_width = 400;
    metrics.logical_height = 800;
    return metrics;
}

// One window: root -> safe (the SafeArea node) -> content (fills what is left).
struct Fixture {
    explicit Fixture(bool reduced_motion = false, bool margin = false)
        : root(1),
          loop(clock) {
        safe = &root.add_child(std::make_unique<Node>(2));
        safe->set_element_kind("View");
        safe->set_class_name(margin ? "fill tsafe safe-mode-margin" : "fill tsafe");
        content = &safe->add_child(std::make_unique<Node>(3));
        content->set_element_kind("View");
        content->set_class_name("fill");
        tessera::app::HostConfig config;
        config.width = 400.0f;
        config.height = 800.0f;
        config.reduced_motion = reduced_motion;
        host = std::make_unique<tessera::app::AppHost>(
            root,
            tessera::ui::style::compile_stylesheet(
                ".fill { flex-grow: 1; display: flex; flex-direction: column; }"),
            loop, config);
    }

    void frame() {
        (void)host->begin_frame(kFrame);
        host->end_frame();
    }

    tessera::runtime::ManualClock clock;
    Node root;
    Node* safe = nullptr;
    Node* content = nullptr;
    tessera::runtime::RuntimeLoop loop;
    std::unique_ptr<tessera::app::AppHost> host;
};

} // namespace

int main() {
    // Notched phone: the first metrics apply at once.
    {
        Fixture f;
        auto metrics = phone();
        metrics.insets = {0, 24, 0, 0};
        f.host->set_window_metrics(metrics);
        f.frame();
        expect(near(f.content->world_bounds().y, 24.0f), "the content starts below the status bar");
        expect(near(f.content->world_bounds().height, 776.0f), "the content fills the rest");
        expect(near(f.safe->world_bounds().y, 0.0f) && near(f.safe->world_bounds().height, 800.0f),
               "padding mode keeps the SafeArea node itself edge to edge");

        // Static window, unchanged insets: no layout work, nothing due.
        const std::size_t runs = f.host->layout_runs();
        f.host->set_window_metrics(metrics);
        const auto idle = f.host->begin_frame(kFrame);
        f.host->end_frame();
        expect(!idle.tick.needs_layout && f.host->layout_runs() == runs,
               "unchanged insets cause no layout");
    }

    // Keyboard: the bottom inset eases up while the top edge stays put.
    {
        Fixture f;
        auto metrics = phone();
        metrics.insets = {0, 24, 0, 0};
        f.host->set_window_metrics(metrics);
        f.frame();
        metrics.ime_insets = {0, 0, 0, 300};
        f.host->set_window_metrics(metrics);
        f.frame();
        const float after_one = f.content->world_bounds().height;
        expect(after_one < 776.0f && after_one > 476.0f, "one frame is part of the way");
        expect(near(f.content->world_bounds().y, 24.0f), "the top edge does not move");
        float previous = after_one;
        bool monotonic = true;
        for (int i = 0; i < 90; ++i) {
            f.frame();
            const float height = f.content->world_bounds().height;
            monotonic = monotonic && height <= previous + 0.01f;
            previous = height;
        }
        expect(monotonic, "the keyboard inset only grows while easing");
        expect(near(f.content->world_bounds().height, 476.0f), "it settles on the keyboard height");
        const std::size_t runs = f.host->layout_runs();
        f.frame();
        expect(f.host->layout_runs() == runs, "a settled animation costs no layout");
    }

    // Reduced motion applies the final value at once.
    {
        Fixture f(true);
        auto metrics = phone();
        f.host->set_window_metrics(metrics);
        f.frame();
        metrics.ime_insets = {0, 0, 0, 300};
        f.host->set_window_metrics(metrics);
        f.frame();
        expect(near(f.content->world_bounds().height, 500.0f), "reduced motion jumps to the end");
    }

    // A fractional `minimum` length floors the side even with no window insets (issue #301).
    {
        Fixture f;
        f.safe->set_class_name("fill tsafe safe-edges-top safe-min-12.5");
        f.host->set_window_metrics(phone());
        f.frame();
        expect(std::fabs(f.content->world_bounds().y - 12.5f) < 0.05f,
               "a fractional minimum floors the top edge");
    }

    // Margin mode leaves the node's own background out of the unsafe area.
    {
        Fixture f(false, true);
        auto metrics = phone();
        metrics.insets = {0, 24, 0, 0};
        f.host->set_window_metrics(metrics);
        f.frame();
        expect(near(f.safe->world_bounds().y, 24.0f) && near(f.safe->world_bounds().height, 776.0f),
               "margin mode shrinks the SafeArea node");
    }

    // A focused text field is scrolled into view while the keyboard inset grows (issue #301).
    {
        Node root(1);
        auto safe = std::make_unique<Node>(2);
        safe->set_element_kind("View");
        safe->set_class_name("fill tsafe safe-edges-bottom");
        auto scroll = std::make_unique<Node>(3);
        scroll->set_element_kind("Scroll");
        scroll->set_class_name("fill scroll");
        Node* scroll_ptr = scroll.get();
        scroll->set_scrollable_y(true);
        auto tall = std::make_unique<Node>(4);
        tall->set_element_kind("View");
        tall->set_class_name("tall");
        auto spacer = std::make_unique<Node>(5);
        spacer->set_element_kind("View");
        spacer->set_class_name("spacer");
        tall->add_child(std::move(spacer));
        auto field = std::make_unique<Node>(6);
        field->set_element_kind("TextInput");
        field->set_class_name("field");
        field->set_focusable(true);
        field->set_tab_index(0);
        Node* field_ptr = field.get();
        tall->add_child(std::move(field));
        scroll->add_child(std::move(tall));
        safe->add_child(std::move(scroll));
        Node& safe_ref = root.add_child(std::move(safe));
        tessera::runtime::ManualClock clock;
        tessera::runtime::RuntimeLoop loop(clock);
        tessera::app::HostConfig config;
        config.width = 400.0f;
        config.height = 800.0f;
        tessera::app::AppHost host(
            root,
            tessera::ui::style::compile_stylesheet(
                ".fill { flex-grow: 1; display: flex; flex-direction: column; min-height: 0; }"
                ".scroll { flex-grow: 1; display: flex; flex-direction: column; flex-shrink: 1; "
                "min-height: 0; overflow-y: auto; }"
                ".tall { display: flex; flex-direction: column; height: 1000px; flex-shrink: 0; }"
                ".spacer { height: 600px; flex-shrink: 0; }"
                ".field { height: 40px; width: 200px; flex-shrink: 0; }"),
            loop, config);
        const auto frame = [&] {
            (void)host.begin_frame(kFrame);
            host.end_frame();
        };
        tessera::ui::FocusManager focus;
        focus.set_root(root);
        host.attach_focus_manager(focus);
        frame();
        expect(focus.request_focus(field_ptr), "the text field takes focus");
        frame();
        expect(near(scroll_ptr->scroll_y(), 0.0f), "a visible focused field does not scroll");
        expect(field_ptr->world_bounds().height > 0.0f, "the field is laid out");
        const float field_bottom = field_ptr->world_bounds().y + field_ptr->world_bounds().height;
        auto metrics = phone();
        metrics.ime_insets = {0, 0, 0, 400};
        host.set_window_metrics(metrics);
        frame();
        for (int i = 0; i < 120; ++i) {
            frame();
        }
        expect(std::fabs(scroll_ptr->scroll_y() - (field_bottom - 400.0f)) < 0.5f,
               "the growing keyboard scrolls the focused field into view");
        const auto& box = field_ptr->world_bounds();
        const auto& port = scroll_ptr->world_bounds();
        expect(box.y >= port.y - 0.5f && box.y + box.height <= port.y + port.height + 0.5f,
               "the field ends inside the shrunken scrollport");
        (void)safe_ref;
    }

    // Right-to-left start/end and a book-mode hinge resolve through the same arithmetic.
    {
        Fixture f;
        f.safe->set_class_name("fill tsafe safe-edges-start");
        f.safe->set_inline_style_text("direction", "rtl");
        auto metrics = phone();
        metrics.insets = {30, 0, 6, 0};
        f.host->set_window_metrics(metrics);
        f.frame();
        expect(near(f.content->world_bounds().x, 0.0f) &&
                   near(f.content->world_bounds().width, 394.0f),
               "start is the right edge in right-to-left");
    }
    {
        Fixture f;
        auto metrics = phone();
        metrics.fold.orientation = tessera::hal::FoldOrientation::Vertical;
        metrics.fold.occlusion = tessera::hal::FoldOcclusion::Full;
        metrics.fold.hinge_bounds = {180, 0, 40, 800};
        f.host->set_window_metrics(metrics);
        f.frame();
        expect(near(f.content->world_bounds().width, 180.0f), "a single pane keeps the left half");
    }

    return failures == 0 ? 0 : 1;
}
