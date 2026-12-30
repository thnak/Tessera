// SPDX-License-Identifier: MIT

#pragma once

#include "dev_host.hpp"
#include "dev_reload.hpp"
#include "dev_services.hpp"
#include "preview_text.hpp"
#include "project_load.hpp"
#include "scene_canvas_session.hpp"
#include "scene_session_input.hpp"
#include "tessera/harness/json_value.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// One long-running interpreted session over a project folder: load, input, screenshot, reload.
// Time is a manual clock that only input and `advance` move, so a run is reproducible.
namespace tessera::dev {

namespace rhi = tessera::rendering::rhi;

struct DevOptions {
    std::filesystem::path project;
    std::filesystem::path packages_dir;             // empty: the loader's default
    std::vector<std::filesystem::path> stylesheets; // attached like the app's C++ attaches them
    std::vector<std::filesystem::path> fonts;       // empty: boxes without text
    std::filesystem::path theme_asset;              // empty: tessera.json `assets.theme`
    std::string theme_id;
    std::filesystem::path state_dir; // snapshots, and the `useStorage` store when `persist`
    bool persist = false;
    std::string route = "/";
    float width = 0.0F; // 0: tessera.json `window.width`
    float height = 0.0F;
    float scale = 1.0F;
    bool dark = false;
    bool mocks = true;                       // serve calls from the project's `*.mock.ts` files
    std::vector<std::string> mock_overrides; // app binary: the interfaces a mock answers
    std::string backend = "vulkan";
    Program program;                    // the app's composition root, when this is its dev binary
    std::filesystem::path default_font; // used when neither the command line nor the app names one
    rhi::Device* device = nullptr;      // borrowed (the window's); null: an offscreen device
    bool live = false;                  // a window shows it: time is real, not moved by input
};

// `window.width` / `window.height` of the project's tessera.json, or 0.
[[nodiscard]] std::pair<float, float> window_size(const std::filesystem::path& project);

class DevSession {
public:
    // Fails only when the tool cannot run at all (no device, unreadable font or folder). A project
    // that does not compile opens with its diagnostics and no tree.
    [[nodiscard]] static std::expected<std::unique_ptr<DevSession>, std::string>
    open(DevOptions options);
    ~DevSession();

    DevSession(const DevSession&) = delete;
    DevSession& operator=(const DevSession&) = delete;

    // Reads the project again and applies it, carrying state. False keeps the last good tree and
    // leaves the reason in `build_diagnostics()`.
    bool reload();
    // True when a watched file changed since the last `reload()`.
    [[nodiscard]] bool changed_on_disk() const;
    // `reload()` in two steps, for a build made elsewhere (dev_reloader.hpp).
    [[nodiscard]] ReloadRequest reload_request() const;
    bool apply_reload(ReloadBuild build);
    // The next `reload()` applies this build instead of making one; nullopt withdraws it.
    void offer_build(std::optional<ReloadBuild> build) {
        offered_ = std::move(build);
    }
    // The signature of the files the last reload read.
    [[nodiscard]] std::uint64_t signature() const noexcept {
        return signature_;
    }

    [[nodiscard]] bool running() const noexcept {
        return canvas_->started();
    }
    // Input. Each returns why it did nothing, or an empty string.
    std::string click(std::uint64_t automation_id);
    std::string click_at(float x, float y);
    std::string click_text(std::string_view text);
    std::string type(std::string_view text);
    std::string key(std::string_view name, std::uint32_t modifiers);
    std::string navigate(std::string_view path);
    std::string back();
    std::string advance(std::uint64_t milliseconds);
    std::string resize(float width, float height, float scale);
    // One reload for both.
    bool set_appearance(std::optional<bool> dark, std::optional<std::string> theme);

    [[nodiscard]] std::expected<tessera::ui::automation::UiSnapshot, std::string> snapshot() const;
    // Writes a PNG. A live session only starts it: `poll_screenshot()` finishes it.
    [[nodiscard]] std::string screenshot(const std::filesystem::path& path);
    // Empty while the GPU works or when nothing was started; else why it failed, or "".
    [[nodiscard]] std::optional<std::string> poll_screenshot();
    [[nodiscard]] bool screenshot_pending() const noexcept {
        return shot_ != nullptr;
    }
    // Scrolls the container under the point by `dx`, `dy` logical pixels.
    std::string scroll(float x, float y, float dx, float dy);

    // A window's input (dev_window.cpp), and its wheel in notches.
    void pointer_input(cli::PreviewInput::Kind kind, float x, float y, std::uint32_t button,
                       bool shift);
    void key_input(cli::PreviewInput::Kind kind, std::uint32_t key, std::uint32_t modifiers,
                   bool repeat);
    void text_input(cli::PreviewInput::Kind kind, std::string_view text);
    void wheel_input(float x, float y, float wheel_x, float wheel_y);
    // True when the tree differs from the last recorded frame.
    [[nodiscard]] bool needs_frame() const {
        return canvas_->needs_frame();
    }
    // Records the running tree into `commands` for `target`; returns why it could not, or "".
    std::string record(cli::SceneFramePainter& painter, rhi::CommandList& commands,
                       const rhi::RenderTarget& target, float target_scale = 1.0F);

    // Forgets the mocks' sessions, counters and trace, and shows the screen over fresh ones.
    void reset_mocks();

    // Saved state (dev_state.cpp): the document of the whole session, and the named files.
    [[nodiscard]] tessera::harness::JsonValue state_document();
    [[nodiscard]] std::string save_state(std::string_view name);
    [[nodiscard]] std::string load_state(std::string_view name);
    [[nodiscard]] std::string delete_state(std::string_view name);
    // Forgets every cell, the route and the `useStorage` entries, and starts over.
    bool clear_state();
    [[nodiscard]] std::vector<std::string> saved_states() const;

    // Why the last reload did not apply, and the style problems of the running sheets.
    [[nodiscard]] std::vector<DevDiagnostic> diagnostics() const;

    [[nodiscard]] DevHost& host() noexcept {
        return host_;
    }
    [[nodiscard]] cli::CanvasSceneSession& canvas() noexcept {
        return *canvas_;
    }
    [[nodiscard]] const DevOptions& options() const noexcept {
        return options_;
    }
    [[nodiscard]] cli::PreviewTextStack* text() noexcept {
        return text_.get();
    }
    // What the services queued since the last call: answers and changes are applied to the tree.
    void pump();
    // Live mode: moves every clock by `seconds` of real time.
    void tick(double seconds);
    // True while a timer or a service call is still to come.
    [[nodiscard]] bool busy() const;
    [[nodiscard]] double clock() const noexcept {
        return clock_;
    }
    [[nodiscard]] rhi::Device& device() noexcept {
        return *device_;
    }
    [[nodiscard]] float width() const noexcept {
        return width_;
    }
    [[nodiscard]] float height() const noexcept {
        return height_;
    }

private:
    explicit DevSession(DevOptions options);
    // Runs what an input started: animations, a route change, `useStorage` writes.
    void settle();
    // Brings the tree up to what the services and their router say now.
    void sync_services();
    bool sync_route();
    // Puts the app's router where the history now ends (a loaded or cleared state).
    void restore_app_route();
    bool sync_theme();
    [[nodiscard]] tessera::ui::Node* node_under(float x, float y);
    [[nodiscard]] cli::CanvasSessionSource source() const;

    DevOptions options_;
    std::unique_ptr<AppServices> services_; // outlives the tree that reads it
    AppStyle style_;
    DevHost host_;
    std::unique_ptr<rhi::Device> owned_device_;
    rhi::Device* device_ = nullptr;
    std::string route_; // the app router's location the history mirrors
    std::string theme_file_, theme_text_, theme_id_, theme_applied_;
    std::unique_ptr<cli::PreviewTextStack> text_;
    std::unique_ptr<cli::CanvasSceneSession> canvas_;
    std::vector<DevDiagnostic> build_;
    std::vector<std::filesystem::path> watched_; // files outside the project folder
    std::optional<ReloadBuild> offered_;
    std::uint64_t signature_ = 0;
    double clock_ = 0.0;
    double unspent_ms_ = 0.0; // real time of a live window not yet given to the timers
    std::shared_ptr<struct ShotJob> shot_;
    float width_ = 320.0F;
    float height_ = 240.0F;
};

} // namespace tessera::dev
