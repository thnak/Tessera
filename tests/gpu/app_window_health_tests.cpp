// SPDX-License-Identifier: MIT
//
// The updater health report of the window driver (#1862): a presented frame confirms a pending
// version, a window that presents nothing does not, and a `Manual` app reports itself. Uses a real
// install directory under the working directory. Skips without a window or presentation surface.

#include "tessera/app/window.hpp"
#include "tessera/appfw/update/install_settings.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

namespace fs = std::filesystem;
namespace update = tessera::appfw::update;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_health: " << message << "\n";
    }
    return condition;
}

void put(const fs::path& path, std::string_view text) {
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

// A fresh install whose version 1.1.0 was just applied and still needs a health report.
bool install(const fs::path& root) {
    fs::remove_all(root);
    fs::create_directories(root / "slots" / "a");
    update::InstallSettings settings;
    settings.install.id = "com.example.health";
    settings.install.platform = "linux-x86_64";
    const auto key = update::parse_public_key(std::string(64, 'a'));
    if (!key) {
        return false;
    }
    settings.install.keys.push_back(*key);
    put(root / "slots" / "a" / "updater.json", update::encode_install_settings(settings));
    put(root / "slots" / "a" / "payload.json", "{\"version\":\"1.1.0\"}\n");
    put(root / "current", "a\n");
    update::UpdateState state;
    state.active_version = "1.1.0";
    state.channel = "stable";
    state.pending = true;
    state.launches = 1;
    const auto encoded = update::encode_state(state);
    if (!encoded) {
        return false;
    }
    put(root / "state.json", *encoded);
    return true;
}

bool pending(const fs::path& root) {
    std::ifstream in(root / "state.json", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const auto state = update::decode_state(text);
    return !state || state->pending;
}

struct Outcome {
    bool available = false;
    bool threw = false;
};

// One app lifetime; the report in flight has finished when this returns.
Outcome launch(tessera::app::HealthReport mode, const std::string& font, int frames, bool manual) {
    Outcome outcome;
    tessera::ui::Node root(1);
    tessera::app::WindowOptions options;
    options.title = "Tessera health";
    options.width = 160;
    options.height = 120;
    options.visible = false;
    options.font_path = font;
    options.health_report = mode;
    try {
        tessera::app::WindowHost host(root, tessera::ui::style::compile_stylesheet("View { }"),
                                      options);
        outcome.available = host.available();
        if (outcome.available && frames > 0) {
            (void)host.run(static_cast<std::uint32_t>(frames));
        }
        if (outcome.available && manual) {
            host.report_healthy();
        }
    } catch (const std::exception&) {
        outcome.available = true;
        outcome.threw = true;
    }
    return outcome;
}

int run_cases(const fs::path& root) {
    using tessera::app::HealthReport;
    const fs::path slot = root / "slots" / "a";
    const auto fresh = [&] {
        // Windows cannot remove the working directory, which the last case left inside the install.
        fs::current_path(root.parent_path());
        const bool made = install(root);
        fs::current_path(slot); // as the launcher does
        return made;
    };

    if (!expect(fresh(), "the install is written")) {
        return 1;
    }
    if (!launch(HealthReport::AfterFirstFrame, TESSERA_TEST_FONT, 0, false).available) {
        tessera::testing::out()
            << "app_window_health: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!expect(pending(root), "an app that presents nothing reports nothing")) {
        return 2;
    }

    put(slot / "broken.ttf", "not a font");
    const Outcome broken =
        launch(HealthReport::AfterFirstFrame, (slot / "broken.ttf").string(), 2, false);
    if (!expect(broken.threw && pending(root), "a failed first frame reports nothing")) {
        return 3;
    }

    (void)launch(HealthReport::Manual, TESSERA_TEST_FONT, 2, false);
    if (!expect(pending(root), "a manual app is not reported by its frames")) {
        return 4;
    }
    (void)launch(HealthReport::Manual, TESSERA_TEST_FONT, 0, true);
    if (!expect(!pending(root), "a manual app reports itself")) {
        return 5;
    }

    if (!expect(fresh(), "the install is written again")) {
        return 6;
    }
    (void)launch(HealthReport::AfterFirstFrame, TESSERA_TEST_FONT, 2, false);
    if (!expect(!pending(root), "a presented frame reports the version healthy")) {
        return 7;
    }
    tessera::testing::out() << "app_window_health: ok\n";
    return 0;
}

} // namespace

int main() {
    const fs::path home = fs::current_path();
    const fs::path root = home / "app_window_health_install";
    const int result = run_cases(root);
    fs::current_path(home);
    fs::remove_all(root);
    return result;
}
