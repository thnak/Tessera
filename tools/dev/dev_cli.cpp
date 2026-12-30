// SPDX-License-Identifier: MIT

// The command line of tessera_dev and of every `<app>_dev` binary.
//
// tessera_dev runs a project through the TSX interpreter, without a C++ rebuild.
//
//   tessera_dev PROJECT [options]              a session: JSON lines on stdin and stdout
//   tessera_dev shot PROJECT --out PNG [options]   one screenshot
//
// docs/guides/dev-tool.md describes the options and the commands. Exit codes: 0 done, 1 the
// project produced no screen, 2 usage or setup.

#include "dev_commands.hpp"
#include "dev_window.hpp"
#include "tessera/dev/run.hpp"
#include "tessera/harness/stdio_transport.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

namespace dev = tessera::dev;
namespace harness = tessera::harness;

constexpr std::string_view kUsage =
    "usage: tessera_dev PROJECT [options]                 session: JSON lines on stdin/stdout\n"
    "       tessera_dev shot PROJECT --out PNG [options]  one screenshot\n"
    "\n"
    "  --route PATH | --link URL   the start route (default /)\n"
    "  --width N  --height N       viewport (default: tessera.json window)\n"
    "  --scale F                   device pixels per logical pixel (default 1)\n"
    "  --scheme light|dark         prefers-color-scheme (default light)\n"
    "  --stylesheet FILE           a sheet the app's C++ attaches (repeatable, in order)\n"
    "  --theme-asset FILE          theme asset instead of tessera.json assets.theme\n"
    "  --theme ID                  the active theme of the asset\n"
    "  --font FILE                 text face (repeatable, primary first)\n"
    "  --packages DIR              where unstaged packages are read from\n"
    "  --persist                   keep useStorage values in the state folder\n"
    "  --state-dir DIR             state folder (default PROJECT/.tessera/dev-state)\n"
    "  --state NAME                start from a saved state\n"
    "  --backend vulkan|null\n"
    "  --no-watch                  session only: do not reload on file changes\n"
    "  --no-mocks                  ignore the project's *.mock.ts services\n"
    "  --mock ID                   app binary: a mock answers this interface (repeatable)\n"
    "  --window                    session only: show it in a live window\n";

int usage(std::string_view why) {
    std::cerr << "tessera_dev: " << why << "\n\n" << kUsage;
    return 2;
}

bool number(std::string_view text, float& out) {
    try {
        std::size_t used = 0;
        out = std::stof(std::string(text), &used);
        return used == text.size() && std::isfinite(out) && out > 0.0F;
    } catch (const std::exception&) {
        return false;
    }
}

// `app://orders/42` and `/orders/42` name the same route: the scheme is dropped.
std::string route_of(std::string_view link) {
    if (const std::size_t scheme = link.find("://"); scheme != std::string_view::npos) {
        link.remove_prefix(scheme + 3);
    }
    return link.starts_with('/') ? std::string(link) : "/" + std::string(link);
}

bool send(harness::StdioTransport& transport, std::string_view line) {
    if (!transport.write_line(line)) {
        return false;
    }
    while (transport.pending_write_bytes() > 0) {
        if (const auto flushed = transport.flush_pending(); !flushed) {
            if (flushed.error().code != harness::TransportErrorCode::WouldBlock &&
                flushed.error().code != harness::TransportErrorCode::QueueFull) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    return true;
}

// Waits on input and, between waits, looks for edited files.
int serve(dev::DevSession& session, bool watch) {
    harness::StdioTransport transport(harness::make_process_stdio_stream());
    if (!send(transport, dev::reload_event(session, "ready", session.running()))) {
        return 2;
    }
    constexpr std::chrono::milliseconds kPoll{250};
    auto next_check = std::chrono::steady_clock::now() + kPoll;
    while (true) {
        if (watch && std::chrono::steady_clock::now() >= next_check) {
            next_check = std::chrono::steady_clock::now() + kPoll;
            if (session.changed_on_disk()) {
                const bool ok = session.reload();
                if (!send(transport, dev::reload_event(session, "reload", ok))) {
                    return 2;
                }
            }
        }
        const auto line = transport.read_line();
        if (!line) {
            const harness::TransportErrorCode code = line.error().code;
            if (code == harness::TransportErrorCode::WouldBlock) {
                (void)transport.wait_readable(kPoll);
                continue;
            }
            if (code == harness::TransportErrorCode::Closed ||
                code == harness::TransportErrorCode::IoError) {
                return 0;
            }
            if (!send(transport, R"({"event":"error","message":"unreadable request line"})")) {
                return 2;
            }
            continue;
        }
        const dev::DevReply reply = dev::handle_request(session, *line);
        if (!send(transport, reply.line)) {
            return 2;
        }
        if (reply.close) {
            return 0;
        }
    }
}

// Makes every path of the command line absolute, then makes the project the working directory.
bool enter_project(tessera::dev::DevOptions& options, std::string& output) {
    namespace fs = std::filesystem;
    std::error_code error;
    const auto absolute = [&error](fs::path& path) {
        if (!path.empty()) {
            path = fs::absolute(path, error);
        }
    };
    absolute(options.project);
    absolute(options.packages_dir);
    absolute(options.theme_asset);
    absolute(options.state_dir);
    for (fs::path& path : options.stylesheets) {
        absolute(path);
    }
    for (fs::path& path : options.fonts) {
        absolute(path);
    }
    if (!output.empty()) {
        output = fs::absolute(output, error).string();
    }
    fs::current_path(options.project, error);
    return !error;
}

} // namespace

namespace tessera::dev {

bool load_start_state(DevSession& session, const std::string& name) {
    if (const std::string failure = session.load_state(name); !failure.empty()) {
        std::cerr << "tessera_dev: " << failure << "\n";
        return false;
    }
    for (const std::string& cell : session.canvas().preview()->dropped_cells()) {
        std::cerr << "tessera_dev: state no longer matches, initializer used: " << cell << "\n";
    }
    return true;
}

int run_cli(int argc, char** argv, const Program& program) {
    dev::DevOptions options;
    options.program = program;
    std::string output;
    std::string state_name;
    bool shot = false;
    bool watch = true;
    bool window = false;
    int first = 1;
    if (argc > 1 && std::string_view(argv[1]) == "shot") {
        shot = true;
        first = 2;
    }
    for (int i = first; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::cout << kUsage;
            return 0;
        }
        if (arg == "--persist") {
            options.persist = true;
            continue;
        }
        if (arg == "--no-mocks") {
            options.mocks = false;
            continue;
        }
        if (arg == "--no-watch") {
            watch = false;
            continue;
        }
        if (arg == "--window" && !shot) {
            window = true;
            continue;
        }
        if (!arg.starts_with('-')) {
            if (!options.project.empty()) {
                return usage("one project folder");
            }
            options.project = arg;
            continue;
        }
        if (i + 1 >= argc) {
            return usage("`" + std::string(arg) + "` needs a value or is unknown");
        }
        const std::string_view value(argv[++i]);
        bool ok = true;
        if (arg == "--route" || arg == "--link") {
            options.route = route_of(value);
        } else if (arg == "--width") {
            ok = number(value, options.width);
        } else if (arg == "--height") {
            ok = number(value, options.height);
        } else if (arg == "--scale") {
            ok = number(value, options.scale) && options.scale <= 4.0F;
        } else if (arg == "--scheme") {
            ok = value == "light" || value == "dark";
            options.dark = value == "dark";
        } else if (arg == "--stylesheet") {
            options.stylesheets.emplace_back(value);
        } else if (arg == "--theme-asset") {
            options.theme_asset = value;
        } else if (arg == "--theme") {
            options.theme_id = value;
        } else if (arg == "--font") {
            options.fonts.emplace_back(value);
        } else if (arg == "--packages") {
            options.packages_dir = value;
        } else if (arg == "--state-dir") {
            options.state_dir = value;
        } else if (arg == "--state") {
            state_name = value;
        } else if (arg == "--mock") {
            ok = program.make_app != nullptr; // tessera_dev serves every bound mock already
            options.mock_overrides.emplace_back(value);
        } else if (arg == "--backend") {
            options.backend = value;
        } else if (arg == "--out" && shot) {
            output = value;
        } else {
            return usage("unknown option `" + std::string(arg) + "`");
        }
        if (!ok) {
            return usage("bad value for `" + std::string(arg) + "`");
        }
    }
    if (options.project.empty() && program.project != nullptr) {
        options.project = program.project;
    }
    if (options.project.empty()) {
        return usage("no project folder");
    }
    if (shot && output.empty()) {
        return usage("`shot` needs --out");
    }
#if defined(TESSERA_DEV_DEFAULT_FONT)
    if (std::filesystem::is_regular_file(TESSERA_DEV_DEFAULT_FONT)) {
        options.default_font = TESSERA_DEV_DEFAULT_FONT;
    }
#endif
    // An app's C++ reads its files relative to its project root, so the dev binary runs there.
    // Paths of the command line stay relative to where it was started.
    if (program.make_app != nullptr && !enter_project(options, output)) {
        return usage("`" + options.project.generic_string() + "` is not a folder");
    }
    if (window) {
        return serve_window(std::move(options), watch, state_name);
    }
    auto session = dev::DevSession::open(std::move(options));
    if (!session) {
        std::cerr << "tessera_dev: " << session.error() << "\n";
        return 2;
    }
    if (!state_name.empty() && !load_start_state(**session, state_name)) {
        return 2;
    }
    if (!shot) {
        return serve(**session, watch);
    }
    for (const dev::DevDiagnostic& entry : (*session)->diagnostics()) {
        std::cerr << entry.severity << " " << entry.code << ": " << entry.message << "\n";
    }
    if (!(*session)->running()) {
        return 1;
    }
    if (const std::string failure = (*session)->screenshot(output); !failure.empty()) {
        std::cerr << "tessera_dev: " << failure << "\n";
        return 2;
    }
    return 0;
}

} // namespace tessera::dev
