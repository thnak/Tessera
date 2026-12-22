// SPDX-License-Identifier: MIT
//
// `TwoPane` layout end to end (docs/specs/components/TwoPane.md, safe-area-v1.md section 4): the
// classes `packages/tessera-ui/TwoPane.tsx` emits run with `two-pane.css` in the app host against
// the simulated fold postures: a single pane on a flat window, two side-by-side panes with the
// hinge band between them in book mode, and two stacked panes in tabletop mode.

#include "tessera/app/host.hpp"
#include "tessera/hal/fold_posture.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#ifndef TESSERA_TWO_PANE_CSS
#error "TESSERA_TWO_PANE_CSS must be defined by the build"
#endif

namespace {

namespace ui = tessera::ui;
namespace hal = tessera::hal;

bool near(float a, float b) {
    return std::fabs(a - b) < 0.5f;
}

bool check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "library_two_pane_runtime: " << message << "\n";
    }
    return condition;
}

struct Fixture {
    Fixture()
        : root(1),
          loop(clock) {
        auto two = std::make_unique<ui::Node>(2);
        two->set_element_kind("View");
        two->set_class_name("ttwo");
        two_ = two.get();
        pane1_ = &two->add_child(std::make_unique<ui::Node>(3));
        pane1_->set_element_kind("View");
        pane1_->set_class_name("ttwo-pane ttwo-pane-first");
        pane2_ = &two->add_child(std::make_unique<ui::Node>(4));
        pane2_->set_element_kind("View");
        pane2_->set_class_name("ttwo-pane ttwo-pane-second");
        root.add_child(std::move(two));
        std::ifstream file(TESSERA_TWO_PANE_CSS, std::ios::binary);
        const std::string css((std::istreambuf_iterator<char>(file)),
                              std::istreambuf_iterator<char>());
        tessera::app::HostConfig config;
        config.width = 1000.0f;
        config.height = 700.0f;
        // The fold re-resolves `@media` and `env()` on a prepared sheet; a compiled sheet cannot
        // follow a media change (ADR-048).
        host = std::make_unique<tessera::app::AppHost>(
            root, tessera::ui::style::prepare_stylesheet(css), loop, config);
    }

    void frame() {
        (void)host->begin_frame(1.0 / 60.0);
        host->end_frame();
    }

    tessera::runtime::ManualClock clock;
    ui::Node root;
    ui::Node* two_ = nullptr;
    ui::Node* pane1_ = nullptr;
    ui::Node* pane2_ = nullptr;
    tessera::runtime::RuntimeLoop loop;
    std::unique_ptr<tessera::app::AppHost> host;
};

hal::WindowMetrics fold_metrics(hal::FoldPosture posture) {
    hal::WindowMetrics metrics;
    metrics.logical_width = 1000;
    metrics.logical_height = 700;
    metrics.dpi_scale = 1.0f;
    metrics.fold = hal::fold_info_for(posture, metrics.logical_width, metrics.logical_height);
    return metrics;
}

} // namespace

int main() {
    bool ok = true;
    {
        Fixture f;
        f.frame();
        const auto top = f.pane1_->world_bounds();
        const auto bottom = f.pane2_->world_bounds();
        ok = check(near(top.x, 0.0f) && near(top.y, 0.0f) && near(top.width, 1000.0f) &&
                       near(top.height, 350.0f),
                   "single pane: the first pane fills the top half") &&
             ok;
        ok = check(near(bottom.x, 0.0f) && near(bottom.y, 350.0f) && near(bottom.width, 1000.0f) &&
                       near(bottom.height, 350.0f),
                   "single pane: the second pane stacks under it") &&
             ok;

        // Book: a vertical 24 px hinge centred at x = 488 splits the width into 488 px panes.
        f.host->set_window_metrics(fold_metrics(hal::FoldPosture::Book));
        f.frame();
        const auto left = f.pane1_->world_bounds();
        const auto right = f.pane2_->world_bounds();
        ok = check(near(left.x, 0.0f) && near(left.y, 0.0f) && near(left.width, 488.0f) &&
                       near(left.height, 700.0f),
                   "book: the first pane fills the left segment") &&
             ok;
        ok = check(near(right.x, 512.0f) && near(right.y, 0.0f) && near(right.width, 488.0f) &&
                       near(right.height, 700.0f),
                   "book: the second pane fills the right segment, clear of the hinge") &&
             ok;

        // Tabletop: a horizontal 24 px hinge centred at y = 338 splits the height into 338 px
        // panes.
        f.host->set_window_metrics(fold_metrics(hal::FoldPosture::Tabletop));
        f.frame();
        const auto upper = f.pane1_->world_bounds();
        const auto lower = f.pane2_->world_bounds();
        ok = check(near(upper.x, 0.0f) && near(upper.y, 0.0f) && near(upper.width, 1000.0f) &&
                       near(upper.height, 338.0f),
                   "tabletop: the first pane fills the top segment") &&
             ok;
        ok = check(near(lower.x, 0.0f) && near(lower.y, 362.0f) && near(lower.width, 1000.0f) &&
                       near(lower.height, 338.0f),
                   "tabletop: the second pane fills the bottom segment") &&
             ok;

        // Flat: back to one stacked column.
        f.host->set_window_metrics(fold_metrics(hal::FoldPosture::Flat));
        f.frame();
        const auto flat_top = f.pane1_->world_bounds();
        const auto flat_bottom = f.pane2_->world_bounds();
        ok = check(near(flat_top.width, 1000.0f) && near(flat_top.height, 350.0f) &&
                       near(flat_bottom.y, 350.0f),
                   "flat folds back to the single-pane column") &&
             ok;
    }
    return ok ? 0 : 1;
}
