// SPDX-License-Identifier: MIT
//
// The GTK settings fallback of the Linux appearance source (issue #187): used when the freedesktop
// portal is unavailable. Split from appearance_portal.cpp, which is the D-Bus half; the decode
// itself is the pure `parse_gtk_settings` in include/tessera/hal/portal_appearance.hpp.

#include "appearance_portal.hpp"
#include "tessera/hal/portal_appearance.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace tessera::hal::detail {
namespace {

constexpr std::size_t kMaxGtkSettingsBytes = 64 * 1024;

} // namespace

std::string gtk_settings_path() {
    // GTK reads $XDG_CONFIG_HOME/gtk-3.0/settings.ini, falling back to ~/.config. This is the one
    // environment read in the feature; start() does it, never the frame path.
    auto read_env = [](const char* name) -> std::string {
#if defined(_MSC_VER)
        char* buffer = nullptr;
        std::size_t size = 0;
        if (_dupenv_s(&buffer, &size, name) != 0 || buffer == nullptr) {
            return {};
        }
        std::string value(buffer);
        std::free(buffer);
        return value;
#else
        const char* const value = std::getenv(name);
        return value == nullptr ? std::string{} : std::string{value};
#endif
    };
    std::string base = read_env("XDG_CONFIG_HOME");
    if (base.empty()) {
        const std::string home = read_env("HOME");
        if (home.empty()) {
            return {};
        }
        base = home + "/.config";
    }
    return base + "/gtk-3.0/settings.ini";
}

bool AppearancePortal::attempt_gtk_settings() {
    const std::string path = gtk_settings_path();
    if (path.empty()) {
        return false;
    }
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0 || size > kMaxGtkSettingsBytes) {
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    std::string text(size, '\0');
    if (!file.read(text.data(), static_cast<std::streamsize>(size))) {
        return false;
    }
    const GtkSettingsAnswer answer = parse_gtk_settings(text);
    if (!answer.saw_animations && !answer.saw_dark_theme) {
        return false;
    }
    publish(answer.appearance, AppearanceSource::GtkSettings);
    return true;
}

} // namespace tessera::hal::detail
