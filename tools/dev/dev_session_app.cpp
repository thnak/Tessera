// SPDX-License-Identifier: MIT

// The session's half of the app's C++ (dev_services.hpp): route, theme and observable changes
// applied to the running tree. The watched-file signature lives here too.

#include "dev_session.hpp"
#include "scene_canvas_motion.hpp"

namespace tessera::dev {

namespace fs = std::filesystem;

bool DevSession::sync_route() {
    if (services_ == nullptr || services_->router() == nullptr) {
        return false;
    }
    tessera::appfw::RouterService& router = *services_->router();
    std::string location = router.pathname().get();
    if (const std::string& search = router.search().get(); !search.empty()) {
        location += search.starts_with('?') ? search : "?" + search;
    }
    if (location.empty() || location == route_) {
        return false;
    }
    route_ = location;
    DevRouter& mirror = host_.router();
    const std::vector<std::string>& history = mirror.history();
    if (history.size() >= 2 && history[history.size() - 2] == location) {
        (void)mirror.back();
    } else if (history.back() != location) {
        mirror.push(location);
    }
    return true;
}

void DevSession::restore_app_route() {
    if (services_ != nullptr && services_->router() != nullptr) {
        route_ = host_.router().history().back();
        services_->router()->replace(route_);
        services_->pump();
    }
}

bool DevSession::sync_theme() {
    if (services_ == nullptr || !options_.theme_id.empty()) {
        return false;
    }
    std::string id = services_->app().theme_id();
    if (id.empty() || id == theme_applied_) {
        return false;
    }
    theme_applied_ = std::move(id);
    (void)canvas_->set_theme_asset(theme_file_, theme_text_, theme_applied_);
    return true;
}

// Bounded rounds: a service that changes on every read cannot spin.
void DevSession::sync_services() {
    cli::PreviewSession* preview = canvas_->preview();
    for (int round = 0; round < 4; ++round) {
        bool stale = host_.take_route_change();
        if (services_ != nullptr) {
            services_->pump();
        }
        const bool resumed = preview->resume_pending(); // answers of the app and of mocks
        if (services_ != nullptr) {
            stale = sync_route() || stale;
            stale = services_->take_changed() || stale;
            (void)sync_theme();
        }
        stale = host_.mocks().take_changed() || stale;
        if (stale) {
            preview->refresh();
        } else if (!resumed) {
            return;
        }
    }
}

void DevSession::pump() {
    if (running()) {
        sync_services();
        canvas_->preview()->flush_persisted();
    }
}

void DevSession::tick(double seconds) {
    if (!running() || !(seconds > 0.0)) {
        return;
    }
    if (services_ != nullptr) {
        services_->advance(seconds);
    }
    // Timers count whole milliseconds; the rest waits for the next frame.
    unspent_ms_ += seconds * 1000.0;
    const auto whole = static_cast<std::uint64_t>(unspent_ms_);
    unspent_ms_ -= static_cast<double>(whole);
    host_.mocks().advance(whole);
    canvas_->preview()->advance(whole);
    clock_ += seconds;
    sync_services();
    if (canvas_->animating() || canvas_->needs_frame()) {
        (void)canvas_->animate(clock_);
        (void)canvas_->preview()->run_animation_handlers();
    }
}

bool DevSession::busy() const {
    return (services_ != nullptr && services_->busy()) || host_.mocks().busy() ||
           (running() && (canvas_->preview()->pending_timers() != 0 ||
                          canvas_->preview()->pending_tasks() != 0));
}

// Names, sizes and write times of the project folder and the files given beside it. Dependency,
// build and dot folders are not sources.
std::uint64_t DevSession::signature() const {
    std::uint64_t hash = 1469598103934665603ULL;
    const auto mix = [&hash](std::string_view text) {
        for (const char c : text) {
            hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
        }
    };
    const auto file = [&](const fs::path& path) {
        std::error_code error;
        const auto size = fs::file_size(path, error);
        const auto time = fs::last_write_time(path, error);
        mix(path.generic_string());
        mix(std::to_string(error ? 0 : size));
        mix(std::to_string(error ? 0 : time.time_since_epoch().count()));
    };
    std::error_code error;
    std::size_t seen = 0;
    for (fs::recursive_directory_iterator it(options_.project, error), end;
         !error && it != end && seen < 20000; it.increment(error), ++seen) {
        const std::string name = it->path().filename().generic_string();
        std::error_code type_error;
        if (it->is_directory(type_error)) {
            if (name.starts_with(".") || name == "node_modules" || name.starts_with("build") ||
                name == "generated") {
                it.disable_recursion_pending();
            }
            continue;
        }
        file(it->path());
    }
    for (const fs::path& path : watched_) {
        file(path);
    }
    return hash;
}

bool DevSession::changed_on_disk() const {
    return signature() != signature_;
}

} // namespace tessera::dev
