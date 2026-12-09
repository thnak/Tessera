// SPDX-License-Identifier: MIT
//
// `tessera port-check <vite project>` (ADR-058 section 5 item 1, issue #546).
//
// The command reads `<project>/package.json`, classifies every dependency against the pinned class
// table, and prints the report. `--json` switches the rendering; nothing else changes, so a script
// and a person see the same verdict.

#include "port_check.hpp"
#include "sx_classify.hpp"
#include "sx_names.hpp"
#include "sx_project.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view kUsage =
    "usage: tessera port-check <project-dir> [--json]\n"
    "\n"
    "  Reads <project-dir>/package.json and prints each dependency's port class\n"
    "  (ADR-058): A source-compatible, B shim, C build-time, D not ported.\n"
    "  Exits 0 when nothing blocks the port, 1 when a class-D dependency does,\n"
    "  and 2 when the manifest cannot be used.\n"
    "\n"
    "  --json   print the machine-readable report instead of the text one\n";

// The whole file, or an error worth printing. A missing `package.json` is the ordinary mistake this
// tool exists to catch, so it is reported as itself rather than as an empty report.
bool read_file(const std::string& path, std::string& out, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot read " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

constexpr std::string_view kSxUsage =
    "usage: tessera sx-classify <file|-> [--class <name>]\n"
    "       tessera sx-classify --project <dir> [--out <dir>]\n"
    "\n"
    "  Reads the object literal of a MUI-style sx prop (or `(theme) => ({ ... })`) from <file>\n"
    "  (`-` is stdin) and prints a stylesheet class, the style attribute carrying its dynamic\n"
    "  values as CSS custom properties, and the theme tokens it reads (ADR-113).\n"
    "  Exits 0 when everything was classified, 1 when some entries need manual work, and 2 when\n"
    "  the input cannot be read or parsed.\n"
    "\n"
    "  --project walks every .tsx under <dir>, classifies each sx={...} attribute, and writes next "
    "to\n"
    "  nothing it owns: <out>/<file>.ported.tsx (sx replaced by className and the style attribute) "
    "and\n"
    "  <out>/sx-port.css (default <out> is <dir>/.sx-port). The sources are never modified. Lists "
    "the\n"
    "  theme tokens to define, the entries needing manual work and the elements whose className "
    "or\n"
    "  style must be merged by hand.\n";

int run_sx_project(const std::filesystem::path& root, const std::filesystem::path& out) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        std::cerr << "sx-classify: " << root.string() << " is not a directory\n";
        return 2;
    }
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path& path = it->path();
        if (it->is_directory(ec) &&
            (path.filename() == "node_modules" || path == out || path.filename() == ".sx-port")) {
            it.disable_recursion_pending();
        } else if (it->is_regular_file(ec) && path.extension() == ".tsx" &&
                   path.stem().extension() != ".ported") {
            files.push_back(path);
        }
    }
    std::ranges::sort(files);
    std::string css;
    std::set<std::string> tokens;
    std::vector<std::string> manual;
    std::size_t sites = 0;
    std::size_t files_with_sx = 0;
    for (const fs::path& path : files) {
        std::string text;
        std::string error;
        if (!read_file(path.string(), text, error)) {
            std::cerr << "sx-classify: " << error << "\n";
            return 2;
        }
        const std::string rel = fs::relative(path, root, ec).generic_string();
        const tessera::port_check::SxPortedFile ported =
            tessera::port_check::port_sx_file(text, path.stem().string());
        if (ported.sites == 0) {
            continue;
        }
        ++files_with_sx;
        sites += ported.sites;
        css += "/* " + rel + " */\n" + ported.stylesheet + "\n";
        tokens.insert(ported.tokens.begin(), ported.tokens.end());
        for (const std::string& item : ported.manual) {
            manual.push_back(rel + ": " + item);
        }
        for (const int line : ported.merge) {
            manual.push_back(rel + ":" + std::to_string(line) +
                             " the element already has className or style: merge by hand");
        }
        const fs::path target = out / (rel + ".ported.tsx");
        fs::create_directories(target.parent_path(), ec);
        std::ofstream(target, std::ios::binary) << ported.text;
    }
    if (files_with_sx != 0) {
        fs::create_directories(out, ec);
        std::ofstream(out / "sx-port.css", std::ios::binary) << css;
    }
    std::cout << "sx-classify: " << sites << " sx attribute(s) in " << files_with_sx << " of "
              << files.size() << " .tsx file(s)\n";
    bool header = false;
    for (const std::string& token : tokens) {
        if (tessera::port_check::is_builtin_token(token)) {
            continue; // the bundled themes define it
        }
        std::cout << (header ? "" : "theme tokens to define in the project theme:\n") << "  "
                  << token << "\n";
        header = true;
    }
    for (const std::string& item : manual) {
        std::cout << "manual: " << item << "\n";
    }
    return manual.empty() ? 0 : 1;
}

int run_sx_classify(int argc, char** argv) {
    std::string path;
    std::string project;
    std::string out_dir;
    tessera::port_check::SxOptions options;
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--help" || argument == "-h") {
            std::cout << kSxUsage;
            return 0;
        }
        if (argument == "--project" && index + 1 < argc) {
            project = argv[++index];
            continue;
        }
        if (argument == "--out" && index + 1 < argc) {
            out_dir = argv[++index];
            continue;
        }
        if (argument == "--class" && index + 1 < argc) {
            options.class_name = argv[++index];
        } else if (path.empty() && (argument == "-" || argument.front() != '-')) {
            path = std::string(argument);
        } else {
            std::cerr << "sx-classify: unexpected argument " << argument << "\n" << kSxUsage;
            return 2;
        }
    }
    if (!project.empty()) {
        return run_sx_project(project, out_dir.empty() ? std::filesystem::path(project) / ".sx-port"
                                                       : std::filesystem::path(out_dir));
    }
    if (path.empty()) {
        std::cerr << kSxUsage;
        return 2;
    }
    std::string text;
    if (path == "-") {
        std::ostringstream buffer;
        buffer << std::cin.rdbuf();
        text = buffer.str();
    } else {
        std::string error;
        if (!read_file(path, text, error)) {
            std::cerr << "sx-classify: " << error << "\n";
            return 2;
        }
    }
    const tessera::port_check::SxResult result = tessera::port_check::classify_sx(text, options);
    std::cout << tessera::port_check::render_sx_text(result);
    if (!result.error.empty()) {
        return 2;
    }
    return result.manual.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "sx-classify") {
        return run_sx_classify(argc, argv);
    }
    std::string project;
    bool json = false;
    // ADR-058 spells it `tessera port-check`, and this binary *is* `tessera` today: there is no
    // subcommand dispatcher yet, so the subcommand name may or may not be the first argument. Both
    // spellings work, which is also what lets the test drive the binary directly.
    int first = 1;
    if (argc > 1 && std::string_view(argv[1]) == "port-check") {
        first = 2;
    }
    for (int index = first; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--json") {
            json = true;
            continue;
        }
        if (argument == "--help" || argument == "-h") {
            std::cout << kUsage;
            return 0;
        }
        if (!argument.empty() && argument.front() == '-') {
            std::cerr << "port-check: unknown option " << argument << "\n" << kUsage;
            return 2;
        }
        if (!project.empty()) {
            std::cerr << "port-check: one project at a time\n" << kUsage;
            return 2;
        }
        project = std::string(argument);
    }
    if (project.empty()) {
        std::cerr << kUsage;
        return 2;
    }

    // A trailing slash is what a shell's tab-completion produces, and the report prints the path it
    // was given, so it is normalized here rather than left to make two runs differ.
    while (project.size() > 1 && project.back() == '/') {
        project.pop_back();
    }

    const std::string manifest_path = project + "/package.json";
    std::string text;
    std::string error;
    if (!read_file(manifest_path, text, error)) {
        tessera::port_check::PortReport missing;
        missing.project_path = project;
        missing.error = error;
        std::cout << (json ? tessera::port_check::render_json(missing)
                           : tessera::port_check::render_text(missing));
        return tessera::port_check::exit_code(missing);
    }

    const tessera::port_check::PortReport report =
        tessera::port_check::check_manifest(project, text);
    std::cout << (json ? tessera::port_check::render_json(report)
                       : tessera::port_check::render_text(report));
    return tessera::port_check::exit_code(report);
}
