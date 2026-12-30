// SPDX-License-Identifier: MIT

#pragma once

#include "dev_host.hpp"
#include "preview_text.hpp"
#include "project_load.hpp"
#include "scene_canvas_session.hpp"
#include "tessera/harness/json_value.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/automation/scene_snapshot.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// One long-running interpreted session over a project folder: load, input, screenshot, reload.
// Time is a manual clock that only input and `advance` move, so a run is reproducible.
namespace tessera::dev {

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
    std::string backend = "vulkan";
};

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
    bool set_scheme(bool dark);
    bool set_theme(std::string id);

    [[nodiscard]] std::expected<tessera::ui::automation::UiSnapshot, std::string> snapshot() const;
    [[nodiscard]] std::string screenshot(const std::filesystem::path& path);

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

private:
    explicit DevSession(DevOptions options);
    // Runs what an input started: animations, a route change, `useStorage` writes.
    void settle();
    [[nodiscard]] std::uint64_t signature() const;
    [[nodiscard]] cli::CanvasSessionSource source() const;

    DevOptions options_;
    DevHost host_;
    std::unique_ptr<tessera::rendering::rhi::Device> device_;
    std::unique_ptr<cli::PreviewTextStack> text_;
    std::unique_ptr<cli::CanvasSceneSession> canvas_;
    std::vector<DevDiagnostic> build_;
    std::vector<std::filesystem::path> watched_; // files outside the project folder
    std::uint64_t signature_ = 0;
    double clock_ = 0.0;
    float width_ = 320.0F;
    float height_ = 240.0F;
};

} // namespace tessera::dev
