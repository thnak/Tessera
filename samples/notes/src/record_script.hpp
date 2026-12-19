// SPDX-License-Identifier: MIT
//
// `notes --record DIR [--fps N]`: renders a scripted session as a PNG frame sequence
// (frame_0000.png,
// ...) on the capture path: a manual clock steps 1/fps per frame, so the frames are exact and
// repeatable on lavapipe. The session is the demo video of the README: the list, a search typed
// letter by letter, a note opened and edited, the settings page, dark and Vietnamese. The input is
// the same service calls the widgets make (as the TestApp tests and --script do), not OS events.
#pragma once

#include "app_root.hpp"
#include "tessera/app/window.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace notes {

struct RecordOptions {
    std::string directory;
    std::uint32_t fps = 30;
};

// The seconds of the whole session.
inline constexpr double kRecordSeconds = 17.0;

// Runs frame `frame` of the session's script (state changes only; the host advances after it).
void record_step(AppRoot& root, std::uint32_t frame, std::uint32_t fps);

// Returns 0 on success, 1 on an I/O error and 0 with a "skipped" line without a Vulkan device.
// `start_scene` puts the seeded library and the first route in place; `configure` runs on the host
// (the theme asset); `set_dark` applies the theme the store's dark flag chose.
int run_record(tessera::ui::Node& root, const tessera::ui::style::PreparedStyleSheet& sheet,
               tessera::app::CaptureOptions shot, AppRoot& app_root,
               tessera::ui::UpdateScheduler& scheduler, const RecordOptions& options,
               const std::function<void()>& start_scene,
               const std::function<void(tessera::app::AppHost&, const std::string&)>& configure);

} // namespace notes
