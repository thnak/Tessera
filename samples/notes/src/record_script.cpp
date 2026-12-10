// SPDX-License-Identifier: MIT
#include "record_script.hpp"

#include "tessera/harness/image_compare.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string_view>

namespace notes {
namespace {

// The body typed into the "Release checklist" note (its seeded text plus two lines).
constexpr std::string_view kBody =
    "## Before the tag\n- Update the changelog\n- Run the **full** test suite\n- Announce it\n"
    "- Tag **v1.0**\n- Write the release notes";
constexpr std::string_view kQuery = "release";

// `text` typed one character every `every` frames from frame `first`, as a prefix of `text`.
std::string typed(std::string_view text, std::uint32_t frame, std::uint32_t first,
                  std::uint32_t every) {
    const std::uint32_t chars = frame < first ? 0 : 1 + (frame - first) / every;
    return std::string(text.substr(0, std::min<std::size_t>(chars, text.size())));
}

void apply_theme(void* user, const notes::gen::NotesUi& state) {
    auto* host = *static_cast<tessera::app::AppHost**>(user);
    if (host != nullptr) {
        (void)host->set_theme(state.dark ? "instrument-dark" : "instrument-light");
    }
}

} // namespace

void record_step(AppRoot& root, std::uint32_t frame, std::uint32_t fps) {
    NotesService& notes = root.notes();
    const auto at = [&](double seconds) {
        return static_cast<std::uint32_t>(seconds * static_cast<double>(fps) + 0.5);
    };
    const auto hit = [&](double seconds) { return frame == at(seconds); };

    // 0-3.5 s: the notebook, the cursor walking the list, the Work notebook.
    if (hit(1.0) || hit(1.5) || hit(2.0)) {
        notes.move(1);
    }
    if (hit(2.8)) {
        notes.open_notebook(1);
    }
    if (hit(3.6)) {
        notes.show_all();
    }
    // 4-6 s: search typed letter by letter.
    if (frame >= at(4.0) && frame < at(4.0) + kQuery.size() * 4 + 1 && (frame - at(4.0)) % 4 == 0) {
        notes.search(typed(kQuery, frame, at(4.0), 4));
    }
    // 6 s: open the first hit; 7-10.5 s: edit its body, keep typing; 10.5 s: save.
    if (hit(6.0) && !notes.visible_ids().empty()) {
        notes.open(notes.visible_ids().front());
    }
    if (frame >= at(7.0) && frame <= at(10.0) && (frame - at(7.0)) % 2 == 0) {
        const std::uint32_t known = 66; // the seeded body, typed in one go
        notes.edit_body(std::string(kBody.substr(0, known)) +
                        typed(kBody.substr(known), frame, at(7.0), 2));
    }
    if (hit(10.5)) {
        notes.commit();
    }
    // 11-13 s: the settings page, then dark.
    if (hit(11.2)) {
        root.router().push("/settings");
    }
    if (hit(12.5)) {
        root.ui().setDark(true);
    }
    // 14 s: Vietnamese; 15.5 s: back to the list (dark, Vietnamese).
    if (hit(14.0)) {
        root.locale().change_language("vi");
        root.ui().setLang("vi");
    }
    if (hit(15.5)) {
        notes.search("");
        root.router().push("/notebook/0");
    }
}

int run_record(tessera::ui::Node& root, tessera::ui::style::CompiledStyleSheet sheet,
               tessera::app::CaptureOptions shot, AppRoot& app_root,
               tessera::ui::UpdateScheduler& scheduler, const RecordOptions& options,
               const std::function<void()>& start_scene,
               const std::function<void(tessera::app::AppHost&, const std::string&)>& configure) {
    tessera::app::AppHost* host = nullptr;
    shot.configure_host = [&](tessera::app::AppHost& created) {
        host = &created;
        configure(created, "instrument-light");
    };
    // The store's dark flag is the theme (the window's ThemeSync does the same).
    const auto subscription = app_root.ui().state().subscribe(&apply_theme, &host);
    start_scene();
    const std::uint32_t frames = static_cast<std::uint32_t>(kRecordSeconds * options.fps);
    bool failed = false;
    std::uint32_t written = 0;
    const auto produced = tessera::app::capture_sequence(
        root, std::move(sheet), shot, frames, 1.0 / static_cast<double>(options.fps),
        [&](std::uint32_t index) {
            record_step(app_root, index, options.fps);
            (void)scheduler.flush();
        },
        [&](const tessera::app::CapturedFrame& frame) {
            tessera::harness::RgbaImage image;
            image.width = frame.width;
            image.height = frame.height;
            image.rgba = frame.rgba;
            const auto png = tessera::harness::encode_png(image);
            char name[32];
            std::snprintf(name, sizeof name, "/frame_%04u.png", written++);
            std::ofstream out(options.directory + name, std::ios::binary | std::ios::trunc);
            if (!png || !out.write(png->data(), static_cast<std::streamsize>(png->size()))) {
                failed = true;
            }
        });
    if (!produced) {
        std::cout << "notes: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    if (failed) {
        std::cerr << "notes: cannot write frames into " << options.directory << "\n";
        return 1;
    }
    std::cout << "notes: recorded " << *produced << " frames (" << shot.width << "x" << shot.height
              << " at " << options.fps << " fps) into " << options.directory << "\n";
    return 0;
}

} // namespace notes
