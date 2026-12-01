// SPDX-License-Identifier: MIT
//
// `notes --script NAME`: drives the real window with a deterministic interaction (list cursor,
// hover, a menu, scrolling, typing into the editor, a theme flip) and reports GPU and CPU frame
// time and the frame-target counters per scene. It exists to measure runtime.frameTarget (ADR-083)
// on an application instead of a synthetic page: the same scenes in each mode give an A/B.
#pragma once

#include "app_root.hpp"
#include "tessera/app/window.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdint>
#include <string>

namespace notes {

struct BenchScriptOptions {
    // cursor | sort | typing | theme | all (all = the first three; theme strobes, name it to run
    // it)
    std::string scene = "all";
    std::uint32_t frames = 120;
    std::uint32_t warmup = 30;
    std::string mode_label;
    // check-shot: where the PNG of the window after checking row 0 is written.
    std::string shot_path = "check-shot.png";
};

// Returns 0 on success, 2 for an unknown scene.
int run_bench_script(tessera::app::WindowHost& host, tessera::ui::Node& scene_root, AppRoot& root,
                     tessera::ui::UpdateScheduler& scheduler, const BenchScriptOptions& options);

} // namespace notes
